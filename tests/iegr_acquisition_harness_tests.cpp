/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — deterministic tests for IEGR research acquisition harness.
 * Research/harness only. No production controller or prompt changes.
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#include "config.h"
#include "embedding_engine.h"
#include "fixed_plan_run.h"
#include "iegr_acquisition_harness.h"
#include "iegr_research_index.h"
#include "index_manager.h"
#include "json.hpp"
#include "memory.h"
#include "plan.h"
#include "rag.h"
#include "retrieval_step_query.h"
#include "tools.h"
#include "workflow_engine.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;
namespace IegrAcquisitionHarness = Thoth::IegrAcquisitionHarness;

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

fs::path makeTempPath(const std::string& label) {
    const auto base = fs::temp_directory_path() / "thoth_iegr_acq_harness";
    fs::create_directories(base);
    return base / (label + "-" + std::to_string(getpid()));
}

Thoth::StepResult mockLlmSuccess(const std::string& step_id, const std::string& response) {
    Thoth::StepResult r;
    r.step_id = step_id;
    r.success = true;
    r.data = {{"status", "success"},
              {"data", {{"response", response}}}};
    return r;
}

Thoth::StepResult mockRetrievalSuccess(const std::string& step_id,
                                       const std::string& file,
                                       const std::string& content,
                                       const std::string& effective_query,
                                       const std::string& provenance) {
    Thoth::StepResult r;
    r.step_id = step_id;
    r.success = true;
    r.data = {{"status", "success"},
              {"effective_query", effective_query},
              {"query_provenance", provenance},
              {"data",
               {{"chunks",
                 nlohmann::json::array(
                     {{{"file", file}, {"content", content}}})}}}};
    return r;
}

Plan makeFormulateQfdPlan() {
    Plan plan;
    plan.plan_id = "iegr-acq-qfd";
    plan.goal = "diagnostic join goal";
    plan.plan_origin = "test";
    {
        PlanStep s;
        s.step_id = "r1";
        s.type = StepType::RETRIEVAL;
        s.payload = {{"query", "inspection findings stem leak"}, {"top_k", 1}};
        plan.steps.push_back(s);
    }
    {
        PlanStep s;
        s.step_id = "analyze";
        s.type = StepType::LLM;
        s.depends_on = {"r1"};
        s.description = "Formulate missing OEM guidance need";
        s.payload = {{"prompt", "formulate requirement"}};
        plan.steps.push_back(s);
    }
    {
        PlanStep s;
        s.step_id = "r2";
        s.type = StepType::RETRIEVAL;
        s.depends_on = {"analyze"};
        s.payload = {{"query", "fallback unused broad query"},
                     {"top_k", 1},
                     {"retrieval_mode", "requirement_directed"},
                     {"query_from_depends_on", true}};
        plan.steps.push_back(s);
    }
    {
        PlanStep s;
        s.step_id = "synthesize";
        s.type = StepType::LLM;
        s.depends_on = {"analyze", "r2"};
        s.payload = {{"prompt", "decide RTS"}};
        plan.steps.push_back(s);
    }
    return plan;
}

Plan makeStaticDependsPlan() {
    Plan plan = makeFormulateQfdPlan();
    plan.plan_id = "iegr-acq-static-dep";
    for (auto& s : plan.steps) {
        if (s.step_id == "r2") {
            s.payload = {{"query", "OEM packing guidance return-to-service"},
                         {"top_k", 1},
                         {"retrieval_mode", "requirement_directed"}};
            // depends_on analyze remains; no query_from_depends_on
        }
    }
    return plan;
}

void testClassification() {
    const Plan plan = makeFormulateQfdPlan();
    const auto req = IegrAcquisitionHarness::llmIdsRequiredByRetrieval(plan);
    expect(req.count("analyze") == 1, "analyze is retrieval-required LLM");
    expect(req.count("synthesize") == 0, "synthesize not retrieval-required");
    expect(IegrAcquisitionHarness::isAcquisitionStep(plan.steps[0], plan), "r1 acquisition");
    expect(IegrAcquisitionHarness::isAcquisitionStep(plan.steps[1], plan), "analyze acquisition");
    expect(IegrAcquisitionHarness::isAcquisitionStep(plan.steps[2], plan), "r2 acquisition");
    expect(!IegrAcquisitionHarness::isAcquisitionStep(plan.steps[3], plan),
           "synthesize not acquisition");
    expect(IegrAcquisitionHarness::isFinalSynthesisLlm(plan.steps[3], plan),
           "synthesize is final");
}

void testDependencyOrderAndQfdMock() {
    constexpr const char* kFormulate = "OEM packing guidance unique_token_qfd_zz9";
    const Plan plan = makeFormulateQfdPlan();
    IegrAcquisitionHarness::RunOptions opt;
    opt.goal = plan.goal;
    opt.coverage_groups = {{"g1", {"unique_token_qfd_zz9"}}};

    const auto exec = [&](const PlanStep& step,
                          const std::string&,
                          const Thoth::StepExecutionContext& ctx) -> Thoth::StepResult {
        if (step.step_id == "r1") {
            return mockRetrievalSuccess(
                "r1", "insp.txt", "inspection findings", "inspection findings stem leak",
                Thoth::RetrievalStepQuery::kProvenancePayload);
        }
        if (step.step_id == "analyze") {
            expect(ctx.prior_steps.size() == 1 && ctx.prior_steps[0].step_id == "r1",
                   "analyze sees r1 prior");
            return mockLlmSuccess("analyze", kFormulate);
        }
        if (step.step_id == "r2") {
            // Resolve via production helper (same path WorkflowEngine uses).
            std::vector<Thoth::RetrievalStepQuery::PriorStepView> views;
            for (const auto& p : ctx.prior_steps) {
                views.push_back({p.step_id, p.step_type, p.result});
            }
            const auto eff =
                Thoth::RetrievalStepQuery::resolveEffectiveQuery(step, views);
            expect(eff.query == kFormulate, "qfd effective query from LLM");
            expect(eff.provenance == Thoth::RetrievalStepQuery::kProvenanceDependsOn,
                   "qfd provenance depends_on");
            expect(eff.source_dependency == "analyze", "qfd source analyze");
            return mockRetrievalSuccess(
                "r2", "oem.txt", std::string("doc ") + kFormulate, eff.query, eff.provenance);
        }
        if (step.step_id == "synthesize") {
            bool saw_r1 = false;
            bool saw_r2 = false;
            bool saw_analyze = false;
            for (const auto& p : ctx.prior_steps) {
                if (p.step_id == "r1") {
                    saw_r1 = true;
                }
                if (p.step_id == "r2") {
                    saw_r2 = true;
                }
                if (p.step_id == "analyze") {
                    saw_analyze = true;
                }
            }
            expect(saw_r1 && saw_r2 && saw_analyze, "synthesis priors accumulate evidence+analyze");
            return mockLlmSuccess("synthesize", "RTS decision grounded");
        }
        Thoth::StepResult bad;
        bad.success = false;
        bad.error_message = "unexpected step";
        return bad;
    };

    const auto report = IegrAcquisitionHarness::runDependencyOrderedAcquisition(plan, opt, exec);
    expect(report.outcome == "COMPLETE", "qfd path COMPLETE");
    expect(report.coverage_pass, "qfd coverage pass");
    expect(report.synthesis_invoked, "qfd synthesis invoked");
    expect(report.execution_order.size() == 4, "qfd four steps executed");
    expect(report.execution_order[0] == "r1" && report.execution_order[1] == "analyze"
               && report.execution_order[2] == "r2" && report.execution_order[3] == "synthesize",
           "qfd dependency execution order");
}

void testOrdinaryDependsOnKeepsStaticQuery() {
    constexpr const char* kStatic = "OEM packing guidance return-to-service";
    constexpr const char* kFormulate = "should_not_become_query";
    const Plan plan = makeStaticDependsPlan();
    IegrAcquisitionHarness::RunOptions opt;
    opt.goal = plan.goal;
    opt.coverage_groups = {{"g1", {"OEM packing"}}};

    const auto exec = [&](const PlanStep& step,
                          const std::string&,
                          const Thoth::StepExecutionContext& ctx) -> Thoth::StepResult {
        if (step.step_id == "r1") {
            return mockRetrievalSuccess(
                "r1", "insp.txt", "inspection", "inspection findings stem leak",
                Thoth::RetrievalStepQuery::kProvenancePayload);
        }
        if (step.step_id == "analyze") {
            return mockLlmSuccess("analyze", kFormulate);
        }
        if (step.step_id == "r2") {
            std::vector<Thoth::RetrievalStepQuery::PriorStepView> views;
            for (const auto& p : ctx.prior_steps) {
                views.push_back({p.step_id, p.step_type, p.result});
            }
            const auto eff =
                Thoth::RetrievalStepQuery::resolveEffectiveQuery(step, views);
            expect(eff.query == kStatic, "static depends_on keeps payload query");
            expect(eff.provenance == Thoth::RetrievalStepQuery::kProvenancePayload,
                   "static provenance payload");
            expect(eff.query != kFormulate, "static query not overwritten by LLM");
            return mockRetrievalSuccess("r2", "oem.txt", "OEM packing guidance", eff.query,
                                        eff.provenance);
        }
        if (step.step_id == "synthesize") {
            return mockLlmSuccess("synthesize", "ok");
        }
        Thoth::StepResult bad;
        bad.success = false;
        bad.error_message = "unexpected";
        return bad;
    };

    const auto report = IegrAcquisitionHarness::runDependencyOrderedAcquisition(plan, opt, exec);
    expect(report.outcome == "COMPLETE", "static-dep COMPLETE");
    expect(report.execution_order[1] == "analyze" && report.execution_order[2] == "r2",
           "analyze still runs before dependent retrieval");
}

void testCoverageFailBlocksSynthesis() {
    const Plan plan = makeFormulateQfdPlan();
    IegrAcquisitionHarness::RunOptions opt;
    opt.goal = plan.goal;
    opt.coverage_groups = {{"missing", {"token_never_present_zz"}}};

    const auto exec = [&](const PlanStep& step,
                          const std::string&,
                          const Thoth::StepExecutionContext&) -> Thoth::StepResult {
        if (step.step_id == "r1") {
            return mockRetrievalSuccess(
                "r1", "a.txt", "alpha only", "q", Thoth::RetrievalStepQuery::kProvenancePayload);
        }
        if (step.step_id == "analyze") {
            return mockLlmSuccess("analyze", "need beta");
        }
        if (step.step_id == "r2") {
            return mockRetrievalSuccess(
                "r2", "b.txt", "beta only", "need beta",
                Thoth::RetrievalStepQuery::kProvenanceDependsOn);
        }
        if (step.step_id == "synthesize") {
            expect(false, "synthesize must not run after coverage fail");
            return mockLlmSuccess("synthesize", "should not run");
        }
        Thoth::StepResult bad;
        bad.success = false;
        bad.error_message = "unexpected";
        return bad;
    };

    const auto report = IegrAcquisitionHarness::runDependencyOrderedAcquisition(plan, opt, exec);
    expect(report.outcome == "COVERAGE_GATE_FAIL", "coverage fail outcome");
    expect(!report.coverage_pass, "coverage_pass false");
    expect(!report.synthesis_invoked, "synthesis not invoked");
    expect(report.execution_order.size() == 3, "only acquisition steps ran");
    expect(report.execution_order.back() == "r2", "last acquisition is r2");
}

void testWorkflowEngineQfdIntegration() {
    Config cfg;
    cfg.database_path = makeTempPath("qfd_wf.db").string();
    auto memory = std::make_shared<Memory>(cfg);
    auto engine = std::make_unique<EmbeddingEngine>(EmbeddingEngine::Method::TfIdf);
    auto* idx = new IndexManager(engine.get());
    const std::string body = "targeted requirement phrase unique_xyz";
    const fs::path corpus = makeTempPath("qfd_corpus");
    fs::create_directories(corpus);
    const fs::path need_path = (corpus / "req_need.txt");
    {
        std::ofstream(need_path) << body;
    }
    const auto indexed = Thoth::IegrResearchIndex::indexStandardIegrCorpus(
        idx, engine.get(), corpus, memory.get());
    expect(indexed.ok(), "qfd corpus indexed with production-equivalent TF-IDF");
    expect(indexed.keyword_vocab_trained, "qfd keyword vocab trained");

    auto rag = std::make_shared<RAGPipeline>(std::move(engine), idx, &cfg, memory.get());
    auto registry = std::make_shared<ToolRegistry>();
    Thoth::WorkflowEngine workflow(registry, rag, memory, nullptr, nullptr);
    workflow.setConfig(&cfg);

    Plan plan;
    plan.plan_id = "iegr-wf-qfd";
    plan.goal = "g";
    {
        PlanStep s;
        s.step_id = "formulate";
        s.type = StepType::LLM;
        s.payload = {{"prompt", "formulate"}};
        plan.steps.push_back(s);
    }
    {
        PlanStep s;
        s.step_id = "r-follow";
        s.type = StepType::RETRIEVAL;
        s.depends_on = {"formulate"};
        s.payload = {{"query", "fallback unused broad query"},
                     {"top_k", 1},
                     {"retrieval_mode", "requirement_directed"},
                     {"query_from_depends_on", true}};
        plan.steps.push_back(s);
    }
    // No final synthesis — acquisition-only plan to exercise qfd via WorkflowEngine.
    {
        PlanStep s;
        s.step_id = "synthesize";
        s.type = StepType::LLM;
        s.depends_on = {"r-follow"};
        s.payload = {{"prompt", "synth"}};
        plan.steps.push_back(s);
    }

    // formulate is required by retrieval → acquisition; synthesize is final.
    // But formulate has no RETRIEVAL before it — still acquisition because r-follow depends on it.
    IegrAcquisitionHarness::RunOptions opt;
    opt.goal = plan.goal;
    opt.coverage_groups = {{"g", {"unique_xyz"}}};
    // Use mock LLM for formulate/synthesize; WorkflowEngine for retrieval.
    setenv("THOTH_MOCK_LLM", "true", 1);
    const auto exec = [&](const PlanStep& step,
                          const std::string& plan_id,
                          const Thoth::StepExecutionContext& ctx) -> Thoth::StepResult {
        if (step.step_id == "formulate") {
            return mockLlmSuccess("formulate", "targeted requirement phrase unique_xyz");
        }
        if (step.type == StepType::RETRIEVAL) {
            return workflow.executeStep(step, plan_id, ctx);
        }
        if (step.step_id == "synthesize") {
            // THOTH_MOCK_LLM path
            return workflow.executeStep(step, plan_id, ctx);
        }
        Thoth::StepResult bad;
        bad.success = false;
        bad.error_message = "unexpected";
        return bad;
    };

    const auto report =
        IegrAcquisitionHarness::runDependencyOrderedAcquisition(plan, opt, exec);
    unsetenv("THOTH_MOCK_LLM");

    expect(report.outcome == "COMPLETE", "workflow qfd COMPLETE");
    expect(report.execution_order.size() >= 2, "formulate before retrieval");
    expect(report.execution_order[0] == "formulate" && report.execution_order[1] == "r-follow",
           "formulate then r-follow order");
    bool found_qfd = false;
    for (const auto& row : report.executed_steps) {
        if (row.value("step_id", "") == "r-follow") {
            found_qfd = true;
            expect(row.value("effective_query", "") == "targeted requirement phrase unique_xyz",
                   "WorkflowEngine qfd effective_query");
            expect(row.value("query_provenance", "")
                       == Thoth::RetrievalStepQuery::kProvenanceDependsOn,
                   "WorkflowEngine qfd provenance");
        }
    }
    expect(found_qfd, "r-follow executed row present");
    expect(report.synthesis_invoked, "synthesis after coverage pass");
    expect(report.delivered_context.find("unique_xyz") != std::string::npos,
           "delivered context carries retrieved evidence");
}

void testForcedStyleRThenRThenLlmUnchangedShape() {
    // Forced F-arm shape: no intermediate LLM; coverage then synthesis.
    Plan plan;
    plan.plan_id = "iegr-forced-shape";
    plan.goal = "g";
    {
        PlanStep s;
        s.step_id = "r-a";
        s.type = StepType::RETRIEVAL;
        s.payload = {{"query", "qa"}, {"top_k", 5}, {"retrieval_mode", "requirement_directed"}};
        plan.steps.push_back(s);
    }
    {
        PlanStep s;
        s.step_id = "r-b";
        s.type = StepType::RETRIEVAL;
        s.depends_on = {"r-a"};
        s.payload = {{"query", "qb"}, {"top_k", 5}, {"retrieval_mode", "requirement_directed"}};
        plan.steps.push_back(s);
    }
    {
        PlanStep s;
        s.step_id = "synthesize-rts";
        s.type = StepType::LLM;
        s.depends_on = {"r-a", "r-b"};
        s.payload = {{"prompt", "synth"}};
        plan.steps.push_back(s);
    }

    IegrAcquisitionHarness::RunOptions opt;
    opt.coverage_groups = {{"g", {"token_a"}}, {"h", {"token_b"}}};
    const auto exec = [&](const PlanStep& step,
                          const std::string&,
                          const Thoth::StepExecutionContext&) -> Thoth::StepResult {
        if (step.step_id == "r-a") {
            return mockRetrievalSuccess(
                "r-a", "a.txt", "token_a evidence", "qa",
                Thoth::RetrievalStepQuery::kProvenancePayload);
        }
        if (step.step_id == "r-b") {
            return mockRetrievalSuccess(
                "r-b", "b.txt", "token_b evidence", "qb",
                Thoth::RetrievalStepQuery::kProvenancePayload);
        }
        if (step.step_id == "synthesize-rts") {
            return mockLlmSuccess("synthesize-rts", "ok");
        }
        Thoth::StepResult bad;
        bad.success = false;
        return bad;
    };

    const auto report = IegrAcquisitionHarness::runDependencyOrderedAcquisition(plan, opt, exec);
    expect(report.outcome == "COMPLETE", "forced-shape COMPLETE");
    expect(report.execution_order.size() == 3, "forced-shape three steps");
    expect(report.execution_order[0] == "r-a" && report.execution_order[1] == "r-b"
               && report.execution_order[2] == "synthesize-rts",
           "forced-shape order R→R→LLM");
    expect(report.delivered_context.find("token_a") != std::string::npos
               && report.delivered_context.find("token_b") != std::string::npos,
           "forced-shape accumulated both retrievals");
}

void testFixedPlanContractUnchanged() {
    Plan plan;
    plan.plan_id = "fixed";
    plan.goal = "exactly two step goal";
    {
        PlanStep s;
        s.step_id = "retrieve-context";
        s.type = StepType::RETRIEVAL;
        s.payload = {{"query", "q"}, {"top_k", 5}};
        plan.steps.push_back(s);
    }
    {
        PlanStep s;
        s.step_id = "synthesize";
        s.type = StepType::LLM;
        s.depends_on = {"retrieve-context"};
        s.payload = {{"prompt", "answer"}};
        plan.steps.push_back(s);
    }
    std::string err;
    expect(Thoth::validateFixedExperimentalPlan(plan, plan.goal, err),
           "fixed-plan valid R→LLM still accepted");

    Plan multi = makeFormulateQfdPlan();
    multi.goal = plan.goal;
    expect(!Thoth::validateFixedExperimentalPlan(multi, plan.goal, err),
           "fixed-plan still rejects multi-step graphs");
    expect(err.find("exactly two steps") != std::string::npos,
           "fixed-plan error mentions exactly two steps");
}

void testProtocolPinnedTopKRequestedVsEffective() {
    Plan plan;
    plan.plan_id = "iegr-topk-pin";
    plan.goal = "g";
    {
        PlanStep s;
        s.step_id = "r1";
        s.type = StepType::RETRIEVAL;
        s.payload = {{"query", "q"}, {"top_k", 10}};
        plan.steps.push_back(s);
    }
    {
        PlanStep s;
        s.step_id = "synthesize";
        s.type = StepType::LLM;
        s.depends_on = {"r1"};
        s.payload = {{"prompt", "synth"}};
        plan.steps.push_back(s);
    }

    int seen_payload_top_k = -1;
    IegrAcquisitionHarness::RunOptions opt;
    opt.protocol_top_k = 5;
    opt.coverage_groups = {{"g", {"evidence"}}};
    const auto exec = [&](const PlanStep& step,
                          const std::string&,
                          const Thoth::StepExecutionContext&) -> Thoth::StepResult {
        if (step.step_id == "r1") {
            seen_payload_top_k = step.payload.value("top_k", -1);
            return mockRetrievalSuccess(
                "r1", "a.txt", "evidence text", "q",
                Thoth::RetrievalStepQuery::kProvenancePayload);
        }
        if (step.step_id == "synthesize") {
            return mockLlmSuccess("synthesize", "ok");
        }
        Thoth::StepResult bad;
        bad.success = false;
        return bad;
    };

    const auto report = IegrAcquisitionHarness::runDependencyOrderedAcquisition(plan, opt, exec);
    expect(report.outcome == "COMPLETE", "pinned top_k COMPLETE");
    expect(seen_payload_top_k == 5, "executor receives effective top_k=5");
    bool found = false;
    for (const auto& row : report.executed_steps) {
        if (row.value("step_id", "") != "r1") continue;
        found = true;
        expect(row.value("requested_top_k", -1) == 10, "trace requested_top_k=10");
        expect(row.value("effective_top_k", -1) == 5, "trace effective_top_k=5");
        expect(row.value("protocol_top_k_pin", false), "trace pin applied");
    }
    expect(found, "r1 executed_steps row present");
    // Plan payload left unchanged (pin applies to exec copy only).
    expect(plan.steps[0].payload.value("top_k", -1) == 10,
           "original plan payload top_k unchanged");
}

void testNoProtocolPinLeavesTopKUnchanged() {
    Plan plan;
    plan.plan_id = "iegr-topk-nopin";
    plan.goal = "g";
    {
        PlanStep s;
        s.step_id = "r1";
        s.type = StepType::RETRIEVAL;
        s.payload = {{"query", "q"}, {"top_k", 10}};
        plan.steps.push_back(s);
    }
    {
        PlanStep s;
        s.step_id = "synthesize";
        s.type = StepType::LLM;
        s.depends_on = {"r1"};
        s.payload = {{"prompt", "synth"}};
        plan.steps.push_back(s);
    }

    int seen_payload_top_k = -1;
    IegrAcquisitionHarness::RunOptions opt;
    // protocol_top_k default 0 — no pin
    opt.coverage_groups = {{"g", {"evidence"}}};
    const auto exec = [&](const PlanStep& step,
                          const std::string&,
                          const Thoth::StepExecutionContext&) -> Thoth::StepResult {
        if (step.step_id == "r1") {
            seen_payload_top_k = step.payload.value("top_k", -1);
            return mockRetrievalSuccess(
                "r1", "a.txt", "evidence text", "q",
                Thoth::RetrievalStepQuery::kProvenancePayload);
        }
        if (step.step_id == "synthesize") {
            return mockLlmSuccess("synthesize", "ok");
        }
        Thoth::StepResult bad;
        bad.success = false;
        return bad;
    };

    const auto report = IegrAcquisitionHarness::runDependencyOrderedAcquisition(plan, opt, exec);
    expect(report.outcome == "COMPLETE", "no-pin COMPLETE");
    expect(seen_payload_top_k == 10, "executor receives requested top_k=10");
    for (const auto& row : report.executed_steps) {
        if (row.value("step_id", "") != "r1") continue;
        expect(row.value("requested_top_k", -1) == 10, "no-pin requested=10");
        expect(row.value("effective_top_k", -1) == 10, "no-pin effective=10");
        expect(!row.value("protocol_top_k_pin", true), "no-pin flag false");
    }
}

}  // namespace

int main() {
    testClassification();
    testDependencyOrderAndQfdMock();
    testOrdinaryDependsOnKeepsStaticQuery();
    testCoverageFailBlocksSynthesis();
    testWorkflowEngineQfdIntegration();
    testForcedStyleRThenRThenLlmUnchangedShape();
    testFixedPlanContractUnchanged();
    testProtocolPinnedTopKRequestedVsEffective();
    testNoProtocolPinLeavesTopKUnchanged();

    if (g_failures != 0) {
        std::cerr << "iegr_acquisition_harness_tests: " << g_failures << " failure(s)\n";
        return 1;
    }
    std::cout << "iegr_acquisition_harness_tests: all passed\n";
    return 0;
}
