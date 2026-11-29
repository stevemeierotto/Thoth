/*
 * Exploratory only — not part of locked pilot.
 * Compares D=G-C, D=G, D=G+C using cached Nomic embeds + production GragScorer.
 */
#include "c_direction_pilot.h"
#include "c_direction_pilot_execute.h"
#include "alp_sha256.h"
#include "embedding_engine.h"
#include "grag_scorer.h"
#include "json.hpp"

#include <cmath>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

using namespace Thoth::CDirectionPilot;

namespace {

class FrozenCacheProvider : public EmbedProvider {
public:
    explicit FrozenCacheProvider(
        std::unordered_map<std::string, std::vector<float>> entries, int dim)
        : entries_(std::move(entries)), dim_(dim) {}

    std::vector<float> embed(const std::string& text) override {
        const std::string key = Thoth::sha256Hex(text);
        auto it = entries_.find(key);
        if (it == entries_.end()) {
            throw std::runtime_error("cache miss (no new inference allowed): " + key.substr(0, 16));
        }
        return it->second;
    }
    int dimension() const override { return dim_; }
    std::string backendName() const override { return "frozen_nomic_cache"; }

private:
    std::unordered_map<std::string, std::vector<float>> entries_;
    int dim_;
};

std::unordered_map<std::string, std::vector<float>> loadCacheMap(const std::string& path) {
    std::ifstream in(path);
    if (!in) {
        throw std::runtime_error("cannot open cache " + path);
    }
    nlohmann::json j;
    in >> j;
    std::unordered_map<std::string, std::vector<float>> out;
    for (auto it = j.begin(); it != j.end(); ++it) {
        std::vector<float> v;
        for (const auto& x : it.value()) {
            v.push_back(x.get<float>());
        }
        out[it.key()] = std::move(v);
    }
    return out;
}

std::vector<float> addVec(const std::vector<float>& a, const std::vector<float>& b) {
    std::vector<float> out(a.size());
    for (std::size_t i = 0; i < a.size(); ++i) {
        out[i] = a[i] + (i < b.size() ? b[i] : 0.0f);
    }
    return out;
}

float acquiredNdcgAtK(const std::vector<std::string>& ranked,
                      const std::unordered_map<std::string, Label>& labels,
                      int k) {
    int n_rel = 0;
    for (const auto& kv : labels) {
        if (kv.second == Label::Known) {
            ++n_rel;
        }
    }
    if (n_rel == 0) {
        return 0.0f;
    }
    float idcg = 0.0f;
    const int ideal = std::min(n_rel, k);
    for (int i = 0; i < ideal; ++i) {
        idcg += 1.0f / std::log2(static_cast<float>(i + 2));
    }
    float dcg = 0.0f;
    const int lim = std::min(k, static_cast<int>(ranked.size()));
    for (int i = 0; i < lim; ++i) {
        auto it = labels.find(ranked[static_cast<std::size_t>(i)]);
        if (it != labels.end() && it->second == Label::Known) {
            dcg += 1.0f / std::log2(static_cast<float>(i + 2));
        }
    }
    return idcg > 0.0f ? dcg / idcg : 0.0f;
}

int idRank(const std::vector<std::string>& ranked, const std::string& id) {
    for (std::size_t i = 0; i < ranked.size(); ++i) {
        if (ranked[i] == id) {
            return static_cast<int>(i) + 1;
        }
    }
    return -1;
}

nlohmann::json dumpAgg(const H1Aggregate& h) {
    return {{"mean_delta", h.mean_delta},
            {"median_delta", h.median_delta},
            {"ci_low", h.ci_low},
            {"ci_high", h.ci_high},
            {"n_plus", h.signs.n_plus},
            {"n_zero", h.signs.n_zero},
            {"n_minus", h.signs.n_minus},
            {"decision_label_vs_delta_min", h.decision}};
}

} // namespace

int main(int argc, char** argv) {
    const std::string fixtures =
        argc > 1 ? argv[1] : "tests/fixtures/grag_c_direction";
    const std::string cache_path =
        argc > 2 ? argv[2] : "logs/c_direction_embed_cache_v1_nomic.json";
    const std::string out_path =
        argc > 3 ? argv[3] : "logs/c_direction_explore_gminus_g_gplus.jsonl";

    std::unordered_map<std::string, std::vector<float>> entries;
    try {
        entries = loadCacheMap(cache_path);
    } catch (const std::exception& ex) {
        std::cerr << "FAIL cache: " << ex.what() << "\n";
        return 1;
    }
    const int dim = entries.empty() ? 0 : static_cast<int>(entries.begin()->second.size());
    FrozenCacheProvider provider(std::move(entries), dim);

    std::string err;
    if (!verifyManifestIntegrity(fixtures, &err)) {
        std::cerr << "FAIL manifest: " << err << "\n";
        return 1;
    }
    const auto manifest = loadManifest(fixtures, &err);
    std::vector<ProblemFixture> problems;
    for (const auto& e : manifest.problems) {
        err.clear();
        auto p = loadProblemFile(fixtures + "/" + e.file, &err);
        if (!err.empty()) {
            std::cerr << "FAIL load " << e.file << ": " << err << "\n";
            return 1;
        }
        problems.push_back(std::move(p));
    }

    std::ofstream out(out_path);
    if (!out) {
        std::cerr << "FAIL open output\n";
        return 1;
    }

    const auto cfg = makePhase1Config();
    out << nlohmann::json({
                              {"type", "explore_header"},
                              {"protocol_id", kProtocolId},
                              {"experiment", "direction_ops_gminus_g_gplus"},
                              {"note",
                               "Exploratory; not part of locked pilot. Frozen Nomic "
                               "cache + production GragScorer; no new inference."},
                              {"conditions",
                               nlohmann::json::array({"G_minus_C", "G", "G_plus_C"})},
                              {"fixed_alpha", kFixedAlpha},
                              {"weights",
                               {{"wq", cfg.wq},
                                {"wd", cfg.wd},
                                {"wt", cfg.wt},
                                {"wk", cfg.keyword_weight},
                                {"tau", cfg.direction_threshold}}},
                              {"cache", cache_path},
                              {"dim", dim},
                          })
               .dump()
          << "\n";

    std::map<std::string, std::map<std::string, std::vector<float>>> miss_by;
    std::map<std::string, std::map<std::string, std::vector<float>>> known_by;

    for (const auto& problem : problems) {
        auto tfidf = std::make_unique<EmbeddingEngine>(EmbeddingEngine::Method::TfIdf);
        for (const auto& c : problem.chunks) {
            tfidf->updateVocabulary(c.text);
        }
        tfidf->updateVocabulary(problem.query);

        const auto G = provider.embed(problem.goal);
        const auto Q = provider.embed(problem.query);
        std::vector<std::vector<float>> chunk_embs;
        for (const auto& c : problem.chunks) {
            chunk_embs.push_back(provider.embed(c.text));
        }

        for (const auto& st : problem.stages) {
            if (!st.h1_eligible || st.h3_geometry_only || st.stage_id < 1) {
                continue;
            }
            if (st.c_repr != "text" || st.c_text.empty()) {
                continue;
            }
            const auto C = provider.embed(st.c_text);
            const auto D_sub = GragScorer::compute_direction(G, C);
            const auto D_zero = G;
            const auto D_add = addVec(G, C);

            struct Cond {
                const char* name;
                std::vector<float> D;
            };
            const std::vector<Cond> conds = {
                {"G_minus_C", D_sub},
                {"G", D_zero},
                {"G_plus_C", D_add},
            };

            nlohmann::json stage_row = {
                {"type", "stage_comparison"},
                {"problem_id", problem.problem_id},
                {"stage_id", st.stage_id},
            };
            nlohmann::json cond_arr = nlohmann::json::array();
            std::map<std::string, float> miss_ndcg;
            std::map<std::string, float> acq_ndcg;

            for (const auto& cond : conds) {
                auto scored = scoreInjectedDirection(problem, st.labels, Q, chunk_embs,
                                                     cond.D, /*fixed_alpha*/ true,
                                                     tfidf.get(), problem.query);
                const float acq = acquiredNdcgAtK(scored.ranked_ids, st.labels, kTopK);

                nlohmann::json ranks = nlohmann::json::object();
                for (const auto& id : problem.acquisition_order) {
                    ranks[id] = idRank(scored.ranked_ids, id);
                }

                int miss_rank = -1;
                float mean_known_rank = 0.0f;
                int n_known = 0;
                for (const auto& kv : st.labels) {
                    const int r = idRank(scored.ranked_ids, kv.first);
                    if (kv.second == Label::Missing && miss_rank < 0) {
                        miss_rank = r;
                    }
                    if (kv.second == Label::Known) {
                        mean_known_rank += static_cast<float>(r);
                        ++n_known;
                    }
                }
                if (n_known > 0) {
                    mean_known_rank /= static_cast<float>(n_known);
                }

                cond_arr.push_back({
                    {"condition", cond.name},
                    {"missing_ndcg@5", scored.missing_ndcg},
                    {"acquired_ndcg@5", acq},
                    {"alpha", scored.alpha},
                    {"direction_magnitude_unscaled", vectorL2Norm(cond.D)},
                    {"direction_degenerate", scored.direction_degenerate},
                    {"ranked_ids", scored.ranked_ids},
                    {"acquisition_ranks", ranks},
                    {"first_missing_rank", miss_rank},
                    {"mean_known_rank", mean_known_rank},
                });
                miss_ndcg[cond.name] = scored.missing_ndcg;
                acq_ndcg[cond.name] = acq;
                miss_by[problem.problem_id][cond.name].push_back(scored.missing_ndcg);
                known_by[problem.problem_id][cond.name].push_back(acq);
            }

            stage_row["conditions"] = cond_arr;
            stage_row["paired_missing"] = {
                {"G_minus_C_minus_G", miss_ndcg["G_minus_C"] - miss_ndcg["G"]},
                {"G_plus_C_minus_G", miss_ndcg["G_plus_C"] - miss_ndcg["G"]},
                {"G_plus_C_minus_G_minus_C",
                 miss_ndcg["G_plus_C"] - miss_ndcg["G_minus_C"]},
            };
            stage_row["paired_acquired"] = {
                {"G_minus_C_minus_G", acq_ndcg["G_minus_C"] - acq_ndcg["G"]},
                {"G_plus_C_minus_G", acq_ndcg["G_plus_C"] - acq_ndcg["G"]},
                {"G_plus_C_minus_G_minus_C",
                 acq_ndcg["G_plus_C"] - acq_ndcg["G_minus_C"]},
            };
            out << stage_row.dump() << "\n";
        }
    }

    std::vector<std::string> pids;
    for (const auto& kv : miss_by) {
        pids.push_back(kv.first);
    }

    auto per_means = [&](auto& store, const char* cond) {
        std::vector<float> outv;
        for (const auto& pid : pids) {
            const auto& v = store[pid][cond];
            float s = 0.0f;
            for (float x : v) {
                s += x;
            }
            outv.push_back(s / static_cast<float>(v.size()));
        }
        return outv;
    };
    auto paired = [](const std::vector<float>& x, const std::vector<float>& y) {
        std::vector<float> d;
        d.reserve(x.size());
        for (std::size_t i = 0; i < x.size(); ++i) {
            d.push_back(x[i] - y[i]);
        }
        return d;
    };

    const auto m_sub = per_means(miss_by, "G_minus_C");
    const auto m_g = per_means(miss_by, "G");
    const auto m_add = per_means(miss_by, "G_plus_C");
    const auto a_sub = per_means(known_by, "G_minus_C");
    const auto a_g = per_means(known_by, "G");
    const auto a_add = per_means(known_by, "G_plus_C");

    const auto d_sub_g = paired(m_sub, m_g);
    const auto d_add_g = paired(m_add, m_g);
    const auto d_add_sub = paired(m_add, m_sub);
    const auto da_sub_g = paired(a_sub, a_g);
    const auto da_add_g = paired(a_add, a_g);
    const auto da_add_sub = paired(a_add, a_sub);

    const auto h_sub_g = summarizeH1(d_sub_g);
    const auto h_add_g = summarizeH1(d_add_g);
    const auto h_add_sub = summarizeH1(d_add_sub);
    const auto ha_sub_g = summarizeH1(da_sub_g);
    const auto ha_add_g = summarizeH1(da_add_g);
    const auto ha_add_sub = summarizeH1(da_add_sub);

    nlohmann::json per_prob = nlohmann::json::array();
    for (std::size_t i = 0; i < pids.size(); ++i) {
        per_prob.push_back({
            {"problem_id", pids[i]},
            {"missing_ndcg",
             {{"G_minus_C", m_sub[i]}, {"G", m_g[i]}, {"G_plus_C", m_add[i]}}},
            {"acquired_ndcg",
             {{"G_minus_C", a_sub[i]}, {"G", a_g[i]}, {"G_plus_C", a_add[i]}}},
            {"missing_delta_vs_G",
             {{"G_minus_C", d_sub_g[i]}, {"G_plus_C", d_add_g[i]}}},
            {"acquired_delta_vs_G",
             {{"G_minus_C", da_sub_g[i]}, {"G_plus_C", da_add_g[i]}}},
        });
    }

    out << nlohmann::json({
                              {"type", "explore_summary"},
                              {"n_problems", static_cast<int>(pids.size())},
                              {"bootstrap",
                               {{"engine", "std::mt19937 + uniform_int_distribution"},
                                {"seed", 42},
                                {"replicates", kBootstrapReplicates}}},
                              {"per_problem", per_prob},
                              {"missing_evidence_contrasts",
                               {{"G_minus_C_vs_G", dumpAgg(h_sub_g)},
                                {"G_plus_C_vs_G", dumpAgg(h_add_g)},
                                {"G_plus_C_vs_G_minus_C", dumpAgg(h_add_sub)}}},
                              {"acquired_evidence_contrasts",
                               {{"G_minus_C_vs_G", dumpAgg(ha_sub_g)},
                                {"G_plus_C_vs_G", dumpAgg(ha_add_g)},
                                {"G_plus_C_vs_G_minus_C", dumpAgg(ha_add_sub)}}},
                          })
               .dump()
          << "\n";

    std::cout << "Wrote " << out_path << "\n"
              << "missing G-C vs G:  mean=" << h_sub_g.mean_delta << " CI=["
              << h_sub_g.ci_low << ", " << h_sub_g.ci_high << "] " << h_sub_g.decision
              << "\n"
              << "missing G+C vs G:  mean=" << h_add_g.mean_delta << " CI=["
              << h_add_g.ci_low << ", " << h_add_g.ci_high << "] " << h_add_g.decision
              << "\n"
              << "missing G+C vs G-C: mean=" << h_add_sub.mean_delta << " CI=["
              << h_add_sub.ci_low << ", " << h_add_sub.ci_high << "] "
              << h_add_sub.decision << "\n"
              << "acquired G-C vs G: mean=" << ha_sub_g.mean_delta << " CI=["
              << ha_sub_g.ci_low << ", " << ha_sub_g.ci_high << "]\n"
              << "acquired G+C vs G: mean=" << ha_add_g.mean_delta << " CI=["
              << ha_add_g.ci_low << ", " << ha_add_g.ci_high << "]\n";
    return 0;
}
