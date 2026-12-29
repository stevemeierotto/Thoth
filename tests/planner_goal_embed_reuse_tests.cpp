/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — planner raw-goal embedding and strategy score reuse tests.
 *
 * LLMPlanner::create_plan embeds the raw goal once for strategy and trajectory
 * selection, then save_plan reuses that accepted vector for the plan row. An empty
 * or rejected first vector still lets save_plan embed again. Reuse also removes the
 * second call's independent chance to fail after the first one succeeded.
 * revise_plan has no earlier vector and still embeds in save_plan.
 *
 * Strategy selection embeds each eligible strategy once. The prompt, logs, and
 * experience capture report the score the winner was selected on.
 *
 * Lines starting with "OBSERVED" are deterministic, so runs against two planner
 * builds can be diffed.
 *
 * Artifacts go to the CTest isolation root (thoth_isolate_test). Run through CTest.
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#include "chunkers/code_chunk.h"
#include "config.h"
#include "embedding_engine.h"
#include "executive_controller.h"
#include "grag_scorer.h"
#include "index_manager.h"
#include "llm_interface.h"
#include "llm_planner.h"
#include "memory.h"
#include "mock_inference_client.h"
#include "planner_injection_config.h"
#include "prompt_factory.h"
#include "rag.h"
#include "tools.h"

#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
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
std::vector<float> rawVec(const std::string& text, std::size_t dim = 768) {
    std::vector<float> vec(dim, 0.0f);
    std::istringstream words(text);
    std::string word;
    while (words >> word) {
        vec[std::hash<std::string>{}(word) % dim] += 1.0f;
    }
    return vec;
}

const std::string kGoal = "Investigate cache relay failure and recover the queue";
const std::string kReuseBlock =
    "\n\n[RELEVANT PAST APPROACHES — similar goals, prior success >= 0.6]\n"
    "- Plan ID: past-1\n  Outline: retrieve then summarize\n";
const std::string kRetrievalQuery = "cache relay recovery";

const char* kPlanJson =
    "{\"plan\":["
    "{\"step_id\":\"retrieve-context\",\"step_type\":\"RETRIEVAL\","
    "\"description\":\"Retrieve relevant corpus context\","
    "\"payload\":{\"query\":\"cache relay recovery\",\"top_k\":5}},"
    "{\"step_id\":\"analyze\",\"step_type\":\"LLM\",\"description\":\"Analyze\","
    "\"depends_on\":[\"retrieve-context\"],\"payload\":{}},"
    "{\"step_id\":\"synthesize\",\"step_type\":\"LLM\",\"description\":\"Summarize findings\","
    "\"depends_on\":[\"analyze\"],\"payload\":{}}]}";

/** Records every embed request and injects failures by raw-goal or other-text ordinal. */
struct EmbedLog {
    std::mutex mu;
    std::string raw_goal = kGoal;
    std::vector<std::vector<std::string>> requests;
    int raw_embeds = 0;
    int fail_first = 0;
    int fail_only_call = 0;
    std::size_t first_dim = 0;
    // Single-text requests other than the raw goal. In a bare create_plan these are
    // the strategy embeds.
    int other_embeds = 0;
    std::set<int> fail_other;
    int wrong_dim_other = 0;

    void reset(const std::string& goal = kGoal) {
        std::lock_guard<std::mutex> lock(mu);
        raw_goal = goal;
        requests.clear();
        raw_embeds = fail_first = fail_only_call = 0;
        first_dim = 0;
        other_embeds = wrong_dim_other = 0;
        fail_other.clear();
    }

    int otherCount() {
        std::lock_guard<std::mutex> lock(mu);
        return other_embeds;
    }

    int rawCount() {
        std::lock_guard<std::mutex> lock(mu);
        return raw_embeds;
    }

    std::string sequence() {
        std::lock_guard<std::mutex> lock(mu);
        std::string out;
        for (const auto& inputs : requests) {
            out += out.empty() ? "" : " ";
            for (const auto& text : inputs) {
                if (text.find("completed_steps_summary") != std::string::npos) {
                    out += "C";
                } else if (text.find("\"type\":\"goal\"") != std::string::npos) {
                    out += "G";
                } else if (text == raw_goal) {
                    out += "R";
                } else if (text == kRetrievalQuery) {
                    out += "Q";
                } else {
                    out += "?";
                }
            }
        }
        return out;
    }

    Thoth::InferenceEmbedResult handle(const Thoth::InferenceEmbedRequest& req) {
        std::lock_guard<std::mutex> lock(mu);
        requests.push_back(req.inputs);
        Thoth::InferenceEmbedResult result;
        std::size_t dim = 768;
        if (req.inputs.size() == 1 && req.inputs[0] == raw_goal) {
            ++raw_embeds;
            if (raw_embeds <= fail_first || raw_embeds == fail_only_call) {
                result.ok = false;
                result.error = "mock_raw_goal_embed_fail";
                return result;
            }
            if (first_dim != 0 && raw_embeds == 1) {
                dim = first_dim;
            }
        } else if (req.inputs.size() == 1) {
            ++other_embeds;
            if (fail_other.count(other_embeds) > 0) {
                result.ok = false;
                result.error = "mock_other_embed_fail";
                return result;
            }
            if (other_embeds == wrong_dim_other) {
                dim = 64;
            }
        }
        result.ok = true;
        for (const auto& text : req.inputs) {
            result.embeddings.push_back(rawVec(text, dim));
        }
        return result;
    }
};

struct Rig {
    Config cfg;
    EmbedLog log;
    std::string plan_response = kPlanJson;
    std::string last_plan_prompt;
    std::shared_ptr<Memory> memory;
    std::unique_ptr<IndexManager> index;
    std::shared_ptr<RAGPipeline> rag;
    std::shared_ptr<PromptFactory> prompts;
    std::unique_ptr<LLMInterface> llm;
    std::shared_ptr<LLMPlanner> planner;

    explicit Rig(const fs::path& db) {
        cfg.database_path = db.string();
        cfg.llm_model = "deterministic-fake";
        memory = std::make_shared<Memory>(cfg);

        auto embed = std::make_unique<Thoth::MockInferenceClient>();
        embed->on_embed = [this](const Thoth::InferenceEmbedRequest& req) {
            return log.handle(req);
        };
        auto engine = std::make_unique<EmbeddingEngine>(EmbeddingEngine::Method::External, &cfg);
        engine->setInferenceClientForTests(std::move(embed));
        index = std::make_unique<IndexManager>(engine.get());
        rag = std::make_shared<RAGPipeline>(std::move(engine), index.get(), &cfg, memory.get());
        prompts = std::make_shared<PromptFactory>(*memory, *rag);

        auto generate = std::make_unique<Thoth::MockInferenceClient>();
        generate->on_generate = [this](const Thoth::InferenceGenerateRequest& req) {
            Thoth::InferenceGenerateResult result;
            result.ok = true;
            result.finish_reason = "stop";
            result.elapsed_ms = 1;
            if (req.prompt.find("\nSchema:\n") != std::string::npos) {
                last_plan_prompt = req.prompt;
                result.text = plan_response;
            } else {
                result.text = "The relay recovered after the queue was drained.";
            }
            return result;
        };
        llm = std::make_unique<LLMInterface>(LLMBackend::Ollama, &cfg);
        llm->setInferenceClientForTests(std::move(generate));
        planner = std::make_shared<LLMPlanner>(memory, rag, prompts, llm.get());
        planner->setConfig(&cfg);
    }

    /** The vector the engine returns for `text`, without touching the log. */
    std::vector<float> expected(const std::string& text) {
        std::vector<float> vec = rawVec(text);
        float norm = 0.0f;
        for (float v : vec) {
            norm += v * v;
        }
        norm = std::sqrt(norm);
        for (float& v : vec) {
            v /= norm;
        }
        return vec;
    }

    std::string pin() {
        return rag->engine->makeCompatibilityId();
    }
};

bool sameVec(const std::vector<float>& a, const std::vector<float>& b) {
    if (a.size() != b.size() || a.empty()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::fabs(a[i] - b[i]) > 1e-6f) {
            return false;
        }
    }
    return true;
}

/** Row content that must not depend on where the vector came from. */
void expectRow(Rig& rig, const Plan& plan, const std::string& name) {
    const auto row = rig.memory->loadCognatePlan(plan.plan_id);
    expect(row.has_value(), name + ": plan row saved");
    if (!row) {
        return;
    }
    expect(row->goal == plan.goal, name + ": stored goal text matches the plan");
    expect(row->plan_json == plan.to_json().dump(), name + ": stored plan JSON matches the plan");
    expect(row->status == static_cast<int>(plan.status), name + ": stored status matches the plan");
}

std::vector<float> storedVector(Rig& rig, const Plan& plan) {
    const auto row = rig.memory->loadCognatePlan(plan.plan_id);
    return row ? row->embedding : std::vector<float>{};
}

void testCreatePlanExits(const fs::path& ws) {
    Rig rig(ws / "exits.db");

    rig.log.reset();
    const Plan accepted = rig.planner->create_plan(kGoal);
    expect(accepted.plan_origin == "model", "accepted: model plan used");
    expectCount(rig.log.rawCount(), 1, "accepted: raw goal embedded once");
    expectRow(rig, accepted, "accepted");
    expect(sameVec(storedVector(rig, accepted), rig.expected(kGoal)),
           "accepted: stored vector is the raw-goal vector");

    rig.plan_response = "not a plan";
    rig.log.reset();
    const Plan fallback = rig.planner->create_plan(kGoal);
    expect(fallback.plan_origin != "model" && !fallback.steps.empty(),
           "fallback: programmatic plan used");
    expectCount(rig.log.rawCount(), 1, "fallback: raw goal embedded once");
    expectRow(rig, fallback, "fallback");
    expect(sameVec(storedVector(rig, fallback), rig.expected(kGoal)),
           "fallback: stored vector is the raw-goal vector");
    rig.plan_response = kPlanJson;

    // Oversized Rules make the protected core alone exceed the planner budget.
    const fs::path tmpl = ws / "prompt_templates" / "plan_generation.tmpl";
    fs::create_directories(tmpl.parent_path());
    std::ofstream(tmpl) << "Rules:\n"
                        << std::string(400000, 'r') << "\nSchema:\n{\"plan\":[]}\nGoal: {{goal}}\n";

    rig.last_plan_prompt.clear();
    rig.log.reset();
    const Plan overflow = rig.planner->create_plan(kGoal);
    expect(rig.last_plan_prompt.empty() && !overflow.steps.empty(),
           "core overflow: fallback plan without a model call");
    expectCount(rig.log.rawCount(), 1, "core overflow: raw goal embedded once");
    expectRow(rig, overflow, "core overflow");
    expect(sameVec(storedVector(rig, overflow), rig.expected(kGoal)),
           "core overflow: stored vector is the raw-goal vector");

    // This exit keeps the injected goal on the plan, so the saved goal must be cleaned.
    rig.log.reset();
    const Plan undeliverable =
        rig.planner->create_plan(kGoal + kReuseBlock, "mandatory continuation brief");
    expect(undeliverable.status == PlanStatus::FAILED && undeliverable.steps.empty(),
           "undeliverable continuation: planner fails closed");
    expectCount(rig.log.rawCount(), 1, "undeliverable continuation: raw goal embedded once");
    expectRow(rig, undeliverable, "undeliverable continuation");
    expect(sameVec(storedVector(rig, undeliverable), rig.expected(kGoal)),
           "undeliverable continuation: stored vector is the cleaned-goal vector");
    fs::remove(tmpl);
}

void testRetryAndRejection(const fs::path& ws) {
    Rig rig(ws / "retry.db");
    for (const bool strict : {false, true}) {
        if (strict) {
            setenv("THOTH_EMBED_STRICT", "1", 1);
        } else {
            unsetenv("THOTH_EMBED_STRICT");
        }
        const std::string mode = strict ? "strict" : "non-strict";

        rig.log.reset();
        rig.log.fail_first = 1;
        const Plan retried = rig.planner->create_plan(kGoal);
        expectCount(rig.log.rawCount(), 2, mode + " first failure: save_plan embeds again");
        expectRow(rig, retried, mode + " first failure");
        expect(sameVec(storedVector(rig, retried), rig.expected(kGoal)),
               mode + " first failure: retry vector stored");

        rig.log.reset();
        rig.log.first_dim = 64;
        const Plan mismatched = rig.planner->create_plan(kGoal);
        expectCount(rig.log.rawCount(), 2, mode + " wrong dimension: save_plan embeds again");
        expectRow(rig, mismatched, mode + " wrong dimension");
        expect(sameVec(storedVector(rig, mismatched), rig.expected(kGoal)),
               mode + " wrong dimension: retry vector stored");

        rig.log.reset();
        rig.log.fail_first = 2;
        const Plan failed = rig.planner->create_plan(kGoal);
        expectCount(rig.log.rawCount(), 2, mode + " total failure: both attempts made");
        expectRow(rig, failed, mode + " total failure");
        expect(storedVector(rig, failed).empty(), mode + " total failure: no vector stored");

        // Intended difference: there is no second call left to fail.
        rig.log.reset();
        rig.log.fail_only_call = 2;
        const Plan kept = rig.planner->create_plan(kGoal);
        expect(sameVec(storedVector(rig, kept), rig.expected(kGoal)),
               mode + " second-call failure: accepted vector is still stored");
    }
    unsetenv("THOTH_EMBED_STRICT");
}

void testSelection(const fs::path& ws) {
    Rig rig(ws / "selection.db");
    const auto strategy = [&](const std::string& id, const std::string& text) {
        Memory::CognateStrategyRecord rec;
        rec.strategy_id = id;
        rec.description = text;
        rec.step_pattern_json = "[]";
        rec.success_rate = 0.9f;
        rec.created_at = 1;
        rec.experience_origin = "model";
        expect(rig.memory->saveStrategy(rec), "seed strategy " + id);
    };
    const auto trajectory = [&](const std::string& id, const std::string& text) {
        Memory::CognateTrajectoryRecord rec;
        rec.trajectory_id = id;
        rec.goal = text;
        rec.trajectory_json = "{\"steps\":[]}";
        rec.success_score = 0.9f;
        rec.embedding = rig.expected(text);
        rec.created_at = 1;
        rec.plan_origin = "model";
        rec.embedding_compat_id = rig.pin();
        expect(rig.memory->saveTrajectory(rec), "seed trajectory " + id);
    };
    strategy("strategy-near", "cache relay failure recover the queue");
    strategy("strategy-far", "translate poetry into formal french verse");
    trajectory("trajectory-near", "Investigate cache relay failure and recover the stalled queue");
    trajectory("trajectory-far", "Compose a sonnet about winter mornings");

    const auto check = [&](const std::string& input, const std::string& source, bool reuse,
                           const std::string& name) {
        rig.log.reset(source);
        const Plan plan = rig.planner->create_plan(input);
        expectCount(rig.log.rawCount(), 1, name + ": raw goal embedded once");
        const std::string capture = plan.experience_capture.dump();
        expect(capture.find("strategy-near") != std::string::npos, name + ": near strategy chosen");
        expect(capture.find("trajectory-near") != std::string::npos,
               name + ": near trajectory chosen");
        expect(capture.find("strategy-far") == std::string::npos &&
                   capture.find("trajectory-far") == std::string::npos,
               name + ": unrelated experience left out");
        expect((capture.find("\"plan_reuse_selected\":true") != std::string::npos) == reuse,
               name + ": plan-reuse selection as expected");
        expectRow(rig, plan, name);
        expect(sameVec(storedVector(rig, plan), rig.expected(source)),
               name + ": stored vector matches the saved goal");
        std::cout << "OBSERVED " << name
                  << " prompt=" << std::hash<std::string>{}(rig.last_plan_prompt)
                  << " capture=" << capture << "\n";
    };
    check(kGoal, kGoal, false, "plain goal");
    check(kGoal + "  \n", kGoal + "  \n", false, "trailing whitespace");
    check(kGoal + "  " + kReuseBlock, kGoal, true, "injected reuse with trailing whitespace");

    // A failed first embed selects nothing, even though the save-time retry succeeds.
    rig.log.reset();
    rig.log.fail_first = 1;
    const Plan none = rig.planner->create_plan(kGoal);
    const std::string capture = none.experience_capture.dump();
    expect(capture.find("strategy-near") == std::string::npos &&
               capture.find("trajectory-near") == std::string::npos,
           "failed first embed: no experience selected");
}

/** Metadata of every app-log row for `event` after byte `from`. */
std::vector<nlohmann::json> logRows(const fs::path& log, std::uintmax_t from,
                                    const std::string& event) {
    std::vector<nlohmann::json> rows;
    std::ifstream in(log);
    in.seekg(static_cast<std::streamoff>(from));
    std::string line;
    while (std::getline(in, line)) {
        const auto row = nlohmann::json::parse(line, nullptr, false);
        if (row.is_object() && row.value("event_name", "") == event) {
            rows.push_back(row["metadata"]);
        }
    }
    return rows;
}

void testStrategyScore(const fs::path& ws) {
    const std::string kNear = "cache relay failure recover the queue";
    const std::string kFar = "translate poetry into formal french verse";
    int db = 0;
    const auto makeRig = [&](const std::vector<std::array<std::string, 3>>& strategies) {
        auto rig = std::make_unique<Rig>(ws / ("strategy" + std::to_string(db++) + ".db"));
        for (const auto& [id, description, origin] : strategies) {
            Memory::CognateStrategyRecord rec;
            rec.strategy_id = id;
            rec.description = description;
            rec.step_pattern_json = "[]";
            rec.success_rate = 0.9f;
            rec.created_at = 1;
            rec.experience_origin = origin;
            expect(rig->memory->saveStrategy(rec), "seed strategy " + id);
        }
        rig->log.reset();
        return rig;
    };
    const auto score = [](Rig& rig, const std::string& description) {
        return GragScorer::cosine_similarity(rig.expected(kGoal),
                                             rig.expected(description + " []"));
    };
    // Runs one create_plan and checks every consumer of the score. Empty `id` = no winner.
    const auto check = [&](Rig& rig, const std::string& name, int embeds, const std::string& id,
                           float similarity) {
        const fs::path log = ws / "app_log.jsonl";
        std::error_code ec;
        const std::uintmax_t size = fs::file_size(log, ec);
        const std::uintmax_t from = ec ? 0 : size;
        const Plan plan = rig.planner->create_plan(kGoal);
        expectCount(rig.log.otherCount(), embeds, name + ": strategy embeds");
        const bool injected = !id.empty();

        const auto& selected = plan.experience_capture["observed_planner_context"]["selected"];
        expect(selected.value("strategy_selected", false) == injected &&
                   selected.value("strategy_id", "") == id,
               name + ": expected strategy captured");
        expect(selected.value("strategy_similarity", 0.0f) == similarity,
               name + ": capture has the selection score");

        std::ostringstream header;
        header << "[RELEVANT STRATEGY — similarity " << std::fixed << std::setprecision(2)
               << similarity << "]\n- Strategy ID: " << id << "\n";
        expect(injected ? rig.last_plan_prompt.find(header.str()) != std::string::npos
                        : rig.last_plan_prompt.find("[RELEVANT STRATEGY") == std::string::npos,
               name + ": prompt shows the selection score");

        const auto injections = logRows(log, from, "STRATEGY_INJECTION");
        expect(injections.size() == (injected ? 1u : 0u) &&
                   (!injected || (injections[0].value("strategy_id", "") == id &&
                                  injections[0].value("similarity", -1.0f) == similarity)),
               name + ": injection log has the selection score");
        const auto assemblies = logRows(log, from, "PLANNER_CONTEXT_ASSEMBLY");
        expect(assemblies.size() == 1 &&
                   assemblies[0].value("strategy_injection", !injected) == injected &&
                   assemblies[0].value("strategy_similarity", -1.0f) == similarity,
               name + ": assembly log has the selection score");
        std::cout << "OBSERVED strategy " << name
                  << " prompt=" << std::hash<std::string>{}(rig.last_plan_prompt)
                  << " capture=" << plan.experience_capture.dump() << "\n";
        rig.log.reset();
    };

    auto none = makeRig({});
    check(*none, "no strategies", 0, "", 0.0f);
    auto ineligible = makeRig({{"a", kNear, "unknown"}, {"b", kNear, "fallback"}});
    check(*ineligible, "ineligible only", 0, "", 0.0f);

    auto pair = makeRig({{"far", kFar, "model"}, {"near", kNear, "model"}});
    const float near = score(*pair, kNear);
    check(*pair, "healthy winner", 2, "near", near);

    // Three shared words out of seven or eight put the score on either side of 0.40.
    const std::string above = "cache relay failure alpha beta gamma";
    const std::string below = above + " delta";
    auto low = makeRig({{"below", below, "model"}});
    const float minimum = Thoth::PlannerInjection::kMinStrategySimilarity;
    expect(score(*low, below) < minimum && score(*low, above) >= minimum,
           "threshold fixtures sit on either side of the minimum");
    check(*low, "just below threshold", 1, "", 0.0f);
    auto high = makeRig({{"above", above, "model"}});
    check(*high, "just above threshold", 1, "above", score(*high, above));

    // Equal scores keep the first strategy in repository order.
    auto tied = makeRig({{"tie-b", kNear, "model"}, {"tie-a", kNear, "model"}});
    const std::string first = tied->memory->getAllStrategies().front().strategy_id;
    check(*tied, "tie", 2, first, near);

    for (const bool strict : {false, true}) {
        if (strict) {
            setenv("THOTH_EMBED_STRICT", "1", 1);
        }
        const std::string mode = strict ? "strict " : "non-strict ";
        auto rig = makeRig({{"near", kNear, "model"}});

        rig->log.fail_other = {1};
        check(*rig, mode + "failed strategy embed", 1, "", 0.0f);
        rig->log.wrong_dim_other = 1;
        check(*rig, mode + "wrong strategy dimension", 1, "", 0.0f);
        rig->log.fail_first = 1;
        check(*rig, mode + "failed goal embed", 0, "", 0.0f);

        // Intended difference: there is no repeat embed left to fail, so the score that
        // passed the threshold is reported instead of 0.
        rig->log.fail_other = {2};
        check(*rig, mode + "later embed failure", 1, "near", near);

        // The best strategy fails to embed, so the next qualifying one is chosen.
        auto runner = makeRig({{"near", kNear, "model"}, {"above", above, "model"}});
        const bool near_first = runner->memory->getAllStrategies().front().strategy_id == "near";
        runner->log.fail_other = {near_first ? 1 : 2};
        check(*runner, mode + "best strategy fails", 2, "above", score(*runner, above));
    }
    unsetenv("THOTH_EMBED_STRICT");
}

void testRevision(const fs::path& ws) {
    Rig rig(ws / "revision.db");
    const Plan plan = rig.planner->create_plan(kGoal);
    const nlohmann::json failure = {{"status", "error"}};

    rig.log.reset();
    const Plan revised = rig.planner->revise_plan(plan, failure);
    expectCount(rig.log.rawCount(), 1, "revision: raw goal embedded once");
    expectRow(rig, revised, "revision");
    expect(sameVec(storedVector(rig, revised), rig.expected(kGoal)), "revision: vector stored");

    rig.log.reset();
    rig.log.fail_first = 1;
    const Plan rejected = rig.planner->revise_plan(plan, failure);
    expectCount(rig.log.rawCount(), 1, "revision embed failure: no extra attempt");
    expectRow(rig, rejected, "revision embed failure");
    expect(storedVector(rig, rejected).empty(), "revision embed failure: no vector stored");

    rig.plan_response = "not a plan";
    rig.log.reset();
    const Plan kept = rig.planner->revise_plan(plan, failure);
    expect(kept.steps.size() == plan.steps.size(), "kept revision: existing plan returned");
    expectCount(rig.log.rawCount(), 1, "kept revision: raw goal embedded once");
}

void testGoalLifecycle(const fs::path& ws) {
    Rig rig(ws / "lifecycle.db");
    const std::string session = rig.memory->getActiveSessionId();
    rig.index->setSessionId(session);
    const std::string doc = (ws / "relay.txt").string();
    rig.index->registerAttachmentOwner(doc, session);
    CodeChunk chunk;
    chunk.fileName = doc;
    chunk.symbolName = "chunk";
    chunk.startLine = 1;
    chunk.endLine = 1;
    chunk.code = "cache relay recovery notes for the stalled queue";
    chunk.embedding = rig.expected(chunk.code);
    rig.index->addChunkToIndex(std::move(chunk));

    Thoth::ExecutiveController controller(rig.planner, std::make_shared<ToolRegistry>(), rig.rag,
                                          rig.memory);
    controller.set_llm_interface(rig.llm.get());
    controller.set_config(&rig.cfg);

    const auto run = [&](const std::string& name) {
        rig.log.reset();
        controller.execute_goal(kGoal);
        for (int i = 0; i < 1500; ++i) {
            if (controller.get_current_plan().status == PlanStatus::COMPLETED &&
                !controller.is_running()) {
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        const Plan plan = controller.get_current_plan();
        expect(plan.status == PlanStatus::COMPLETED && plan.steps.size() == 3,
               name + ": three-step plan completed");
        const std::string sequence = rig.log.sequence();
        // G structured goal, R raw goal, GC goal+state batch, Q retrieval query. Steps do
        // not re-embed the unchanged state (cognitive_state_embed_reuse_tests).
        expect(sequence == "G R GC Q", name + ": embed sequence is " + sequence);
        const auto trajectory = rig.memory->loadTrajectory("traj-" + plan.plan_id);
        const nlohmann::json structured = {
            {"schema_version", 2}, {"type", "goal"}, {"content", kGoal}};
        expect(trajectory && sameVec(trajectory->embedding, rig.expected(structured.dump())),
               name + ": trajectory keeps the structured-goal vector");
        return plan;
    };
    const Plan first = run("first goal");
    const Plan second = run("repeat goal");
    expect(first.experience_capture.dump().find("\"plan_reuse_selected\":true") ==
               std::string::npos,
           "first goal: no plan reuse without history");
    expect(second.experience_capture.dump().find("\"plan_reuse_selected\":true") !=
               std::string::npos,
           "repeat goal: past plan reused");
}

} // namespace

int main() {
    const fs::path ws = isolatedWorkspace();
    if (ws.empty()) {
        std::cerr << "Refusing to run outside a test_isolation workspace\n";
        return 2;
    }
    unsetenv("THOTH_EMBED_STRICT");
    testCreatePlanExits(ws);
    testRetryAndRejection(ws);
    testSelection(ws);
    testStrategyScore(ws);
    testRevision(ws);
    testGoalLifecycle(ws);
    if (g_failures > 0) {
        std::cerr << g_failures << " planner goal-embed reuse assertion(s) failed\n";
        return 1;
    }
    std::cout << "All planner goal-embed reuse tests passed\n";
    return 0;
}
