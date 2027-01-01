/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — Stage 4b.1 evaluate operand binding (framework_op refs)
 *
 * Licensed under the MIT License (see LICENSE in the project root)
 */

#include "config.h"
#include "embedding_engine.h"
#include "evaluate_step_operands.h"
#include "evaluate_tool.h"
#include "index_manager.h"
#include "llm_planner.h"
#include "memory.h"
#include "plan.h"
#include "plan_validator.h"
#include "prompt_factory.h"
#include "rag.h"
#include "step_metrics_repository.h"
#include "tools.h"
#include "workflow_engine.h"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>

namespace {

int g_failures = 0;

void expect(bool condition, const std::string& name) {
    if (!condition) {
        std::cerr << "FAIL: " << name << "\n";
        ++g_failures;
    } else {
        std::cout << "PASS: " << name << "\n";
    }
}

PlanStep retrieval(const std::string& id, const std::string& query) {
    PlanStep step;
    step.step_id = id;
    step.description = "retrieve";
    step.type = StepType::RETRIEVAL;
    step.payload = {{"query", query}, {"top_k", 5}};
    return step;
}

PlanStep llm(const std::string& id, const std::vector<std::string>& deps) {
    PlanStep step;
    step.step_id = id;
    step.description = "synthesize";
    step.type = StepType::LLM;
    step.depends_on = deps;
    step.payload = nlohmann::json::object();
    return step;
}

PlanStep evaluateOps(const std::string& id,
                     const std::vector<std::string>& deps,
                     const nlohmann::json& operations) {
    PlanStep step;
    step.step_id = id;
    step.description = "evaluate";
    step.type = StepType::TOOL;
    step.depends_on = deps;
    step.payload = {{"tool", "evaluate"}, {"operations", operations}};
    return step;
}

nlohmann::json frameworkRef(const std::string& from_step, const std::string& op_id) {
    return {
        {"from_step", from_step},
        {"kind", "framework_op"},
        {"op_id", op_id},
        {"field", "result"},
    };
}

nlohmann::json batchRef(const std::string& op_id) {
    return {
        {"kind", "batch_op"},
        {"op_id", op_id},
        {"field", "result"},
    };
}

Thoth::PriorStepContext workflowPrior(const PlanStep& step, const Thoth::StepResult& result) {
    Thoth::PriorStepContext prior;
    prior.step_id = step.step_id;
    prior.step_type = static_cast<int>(step.type);
    prior.description = step.description;
    prior.result = result.data;
    prior.depends_on = step.depends_on;
    prior.tool_name = "evaluate";
    return prior;
}

std::shared_ptr<PromptFactory> makeFactory() {
    static int n = 0;
    Config cfg;
    cfg.database_path =
        (std::filesystem::temp_directory_path()
         / ("thoth_s4b1_planner_" + std::to_string(++n) + ".db"))
            .string();
    auto memory = std::make_shared<Memory>(cfg);
    auto embedder = std::make_unique<EmbeddingEngine>(EmbeddingEngine::Method::TfIdf);
    auto index = new IndexManager(embedder.get());
    auto rag = std::make_shared<RAGPipeline>(std::move(embedder), index);
    return std::make_shared<PromptFactory>(*memory, *rag);
}

}  // namespace

int main() {
    using Thoth::PlanValidator;
    using Thoth::ToolPlanPolicy;
    namespace ESO = Thoth::EvaluateStepOperands;

    ::setenv("THOTH_MOCK_LLM", "true", 1);

    auto factory = makeFactory();

    // --- Planner advertising: bind OFF keeps Stage 4a literal wording ---
    {
        const std::string off = factory->buildPlanPrompt(
            "Compute 12*7", "", "", nullptr, "", "", ToolPlanPolicy::EvaluateOnly, false);
        expect(off.find("never references to other steps") != std::string::npos,
               "bind-off generation keeps literal-only rule");
        expect(off.find("framework_op") == std::string::npos,
               "bind-off generation omits framework_op");

        const std::string on = factory->buildPlanPrompt(
            "Compute 12*7 then check", "", "", nullptr, "", "", ToolPlanPolicy::EvaluateOnly,
            true);
        expect(on.find("framework_op") != std::string::npos,
               "bind-on generation advertises framework_op");
        expect(on.find("unique string id") != std::string::npos,
               "bind-on generation requires unique op ids");
        expect(on.find("llm_extract") != std::string::npos,
               "bind-on generation rejects llm_extract");
        expect(on.find(",84]") == std::string::npos && on.find(", 84]") == std::string::npos,
               "bind-on generation schema avoids derived-literal verify example");
        expect(on.find("\"op\":\"ge\"") != std::string::npos
                   && on.find(",90]") != std::string::npos,
               "bind-on generation schema chains product into goal-leaf threshold");
        expect(on.find("floor of 90") != std::string::npos
                   || on.find("meet a floor of 90") != std::string::npos,
               "bind-on generation includes sample goal with independent literals");
        expect(on.find("re-checks a derived product") != std::string::npos
                   || on.find("same derived value") != std::string::npos,
               "bind-on generation warns against unnecessary derived verification");

        const std::string onRev = factory->buildRevisionPrompt(
            "goal", "{}", "{}", nullptr, ToolPlanPolicy::EvaluateOnly, true);
        expect(onRev.find("framework_op") != std::string::npos,
               "bind-on revision advertises framework_op");
        expect(onRev.find(",84]") == std::string::npos,
               "bind-on revision schema avoids derived-literal verify example");
        expect(onRev.find(",90]") != std::string::npos,
               "bind-on revision schema uses goal-leaf threshold chain");
    }

    // --- Schema retry: binding policy consistent with generation ---
    {
        const std::string schemaOff = Thoth::buildPlannerRetryPrompt(
            "BASE", "bad", "", Thoth::PlannerFailureClass::Schema, ToolPlanPolicy::EvaluateOnly,
            false);
        expect(schemaOff.find("must use literal operands") != std::string::npos,
               "schema retry bind-off requires literal operands");
        expect(schemaOff.find("framework_op") == std::string::npos,
               "schema retry bind-off omits framework_op");

        const std::string schemaOn = Thoth::buildPlannerRetryPrompt(
            "BASE", "bad", "", Thoth::PlannerFailureClass::Schema, ToolPlanPolicy::EvaluateOnly,
            true);
        expect(schemaOn.find("framework_op") != std::string::npos,
               "schema retry bind-on allows framework_op");
        expect(schemaOn.find("must use literal operands") == std::string::npos,
               "schema retry bind-on does not force literal-only");
        expect(schemaOn.find("Goal literal") != std::string::npos
                   || schemaOn.find("Goal literals") != std::string::npos,
               "schema retry bind-on still allows Goal literals");

        const std::string lengthOn = Thoth::buildPlannerRetryPrompt(
            "BASE", "bad", "", Thoth::PlannerFailureClass::Length, ToolPlanPolicy::EvaluateOnly,
            true);
        expect(lengthOn.find("framework_op") != std::string::npos,
               "length retry bind-on keeps framework_op policy");
    }

    // --- Validator: bind OFF rejects refs; bind ON accepts framework_op ---
    {
        Plan plan;
        plan.plan_id = "4b1-val-off";
        plan.goal = "g";
        auto e1 = evaluateOps("e1", {"r1"}, nlohmann::json::array({
            {{"op", "mul"}, {"args", {12, 7}}, {"id", "product"}},
        }));
        auto e2 = evaluateOps("e2", {"r1", "e1"}, nlohmann::json::array({
            {{"op", "eq"},
             {"args", nlohmann::json::array({frameworkRef("e1", "product"), 84})},
             {"id", "equality"}},
        }));
        plan.steps = {retrieval("r1", "q"), e1, e2, llm("s1", {"r1", "e1", "e2"})};
        const auto off = PlanValidator::validateAndRepair(plan, ToolPlanPolicy::EvaluateOnly, false);
        expect(!off.valid, "validator bind-off rejects framework_op refs");
    }
    {
        Plan plan;
        plan.plan_id = "4b1-val-on";
        plan.goal = "g";
        auto e1 = evaluateOps("e1", {"r1"}, nlohmann::json::array({
            {{"op", "mul"}, {"args", {12, 7}}, {"id", "product"}},
        }));
        auto e2 = evaluateOps("e2", {"r1", "e1"}, nlohmann::json::array({
            {{"op", "eq"},
             {"args", nlohmann::json::array({frameworkRef("e1", "product"), 84})},
             {"id", "equality"}},
        }));
        plan.steps = {retrieval("r1", "q"), e1, e2, llm("s1", {"r1", "e1", "e2"})};
        const auto on = PlanValidator::validateAndRepair(plan, ToolPlanPolicy::EvaluateOnly, true);
        expect(on.valid, "validator bind-on accepts framework_op chain");
    }
    {
        Plan plan;
        plan.plan_id = "4b1-missing-dep";
        plan.goal = "g";
        auto e1 = evaluateOps("e1", {"r1"}, nlohmann::json::array({
            {{"op", "mul"}, {"args", {12, 7}}, {"id", "product"}},
        }));
        auto e2 = evaluateOps("e2", {"r1"}, nlohmann::json::array({
            {{"op", "eq"},
             {"args", nlohmann::json::array({frameworkRef("e1", "product"), 84})},
             {"id", "equality"}},
        }));
        plan.steps = {retrieval("r1", "q"), e1, e2, llm("s1", {"r1", "e1", "e2"})};
        const auto v = PlanValidator::validateAndRepair(plan, ToolPlanPolicy::EvaluateOnly, true);
        expect(!v.valid, "validator rejects from_step missing from depends_on");
        expect(v.reason.find("depends_on") != std::string::npos, "missing-dep reason");
    }
    {
        Plan plan;
        plan.plan_id = "4b1-dup-id";
        plan.goal = "g";
        auto e1 = evaluateOps("e1", {"r1"}, nlohmann::json::array({
            {{"op", "mul"}, {"args", {2, 3}}, {"id", "x"}},
            {{"op", "add"}, {"args", {1, 1}}, {"id", "x"}},
        }));
        plan.steps = {retrieval("r1", "q"), e1, llm("s1", {"r1", "e1"})};
        const auto v = PlanValidator::validateAndRepair(plan, ToolPlanPolicy::EvaluateOnly, true);
        expect(!v.valid, "validator rejects duplicate operation ids");
        expect(v.reason.find("duplicate") != std::string::npos, "duplicate-id reason");
    }
    {
        Plan plan;
        plan.plan_id = "4b1-llm-extract";
        plan.goal = "g";
        auto e1 = evaluateOps("e1", {"r1"}, nlohmann::json::array({
            {{"op", "mul"},
             {"args",
              nlohmann::json::array(
                  {{{"from_step", "r1"}, {"kind", "llm_extract"}, {"op_id", "n"}}})},
             {"id", "bad"}},
        }));
        plan.steps = {retrieval("r1", "q"), e1, llm("s1", {"r1", "e1"})};
        const auto v = PlanValidator::validateAndRepair(plan, ToolPlanPolicy::EvaluateOnly, true);
        expect(!v.valid, "validator rejects llm_extract in 4b.1");
        expect(v.reason.find("llm_extract") != std::string::npos
                   || v.reason.find("4b.2") != std::string::npos,
               "llm_extract rejection reason");
    }
    {
        Plan plan;
        plan.plan_id = "4b1-missing-id";
        plan.goal = "g";
        auto e1 = evaluateOps("e1", {"r1"}, nlohmann::json::array({
            {{"op", "mul"}, {"args", {12, 7}}},
        }));
        plan.steps = {retrieval("r1", "q"), e1, llm("s1", {"r1", "e1"})};
        const auto v = PlanValidator::validateAndRepair(plan, ToolPlanPolicy::EvaluateOnly, true);
        expect(!v.valid, "validator requires op ids when binding enabled");
    }
    // --- Plan-time framework_op source must be evaluate TOOL with existing unique op_id ---
    {
        Plan plan;
        plan.plan_id = "4b1-fop-llm-source";
        plan.goal = "g";
        auto e2 = evaluateOps("evaluate-result", {"r1", "double-allotment"}, nlohmann::json::array({
            {{"op", "eq"},
             {"args", nlohmann::json::array({frameworkRef("double-allotment", "doubled"), 108})},
             {"id", "matches"}},
        }));
        plan.steps = {retrieval("r1", "q"), llm("double-allotment", {"r1"}), e2,
                      llm("s1", {"r1", "double-allotment", "evaluate-result"})};
        const auto v = PlanValidator::validateAndRepair(plan, ToolPlanPolicy::EvaluateOnly, true);
        expect(!v.valid, "validator rejects framework_op from LLM source step");
        expect(v.reason.find("not an evaluate TOOL") != std::string::npos,
               "LLM-source rejection reason");
    }
    {
        Plan plan;
        plan.plan_id = "4b1-fop-retrieval-source";
        plan.goal = "g";
        auto e2 = evaluateOps("e2", {"r1"}, nlohmann::json::array({
            {{"op", "eq"},
             {"args", nlohmann::json::array({frameworkRef("r1", "product"), 1})},
             {"id", "bad"}},
        }));
        plan.steps = {retrieval("r1", "q"), e2, llm("s1", {"r1", "e2"})};
        const auto v = PlanValidator::validateAndRepair(plan, ToolPlanPolicy::EvaluateOnly, true);
        expect(!v.valid, "validator rejects framework_op from RETRIEVAL source");
        expect(v.reason.find("not an evaluate TOOL") != std::string::npos,
               "RETRIEVAL-source rejection reason");
    }
    {
        Plan plan;
        plan.plan_id = "4b1-fop-missing-op-id";
        plan.goal = "g";
        auto e1 = evaluateOps("e1", {"r1"}, nlohmann::json::array({
            {{"op", "mul"}, {"args", {12, 7}}, {"id", "product"}},
        }));
        auto e2 = evaluateOps("e2", {"r1", "e1"}, nlohmann::json::array({
            {{"op", "eq"},
             {"args", nlohmann::json::array({frameworkRef("e1", "missing_id"), 84})},
             {"id", "equality"}},
        }));
        plan.steps = {retrieval("r1", "q"), e1, e2, llm("s1", {"r1", "e1", "e2"})};
        const auto v = PlanValidator::validateAndRepair(plan, ToolPlanPolicy::EvaluateOnly, true);
        expect(!v.valid, "validator rejects framework_op op_id absent from source payload");
        expect(v.reason.find("not found") != std::string::npos
                   || v.reason.find("missing_id") != std::string::npos,
               "missing source op_id reason");
    }
    {
        // Positive: binding ON still accepts evaluate→evaluate with declared op_id
        Plan plan;
        plan.plan_id = "4b1-fop-source-ok";
        plan.goal = "g";
        auto e1 = evaluateOps("e1", {"r1"}, nlohmann::json::array({
            {{"op", "mul"}, {"args", {12, 7}}, {"id", "product"}},
            {{"op", "add"}, {"args", {1, 2}}, {"id", "sum"}},
        }));
        auto e2 = evaluateOps("e2", {"r1", "e1"}, nlohmann::json::array({
            {{"op", "ge"},
             {"args", nlohmann::json::array({frameworkRef("e1", "product"), 90})},
             {"id", "meets_floor"}},
        }));
        plan.steps = {retrieval("r1", "q"), e1, e2, llm("s1", {"r1", "e1", "e2"})};
        const auto v = PlanValidator::validateAndRepair(plan, ToolPlanPolicy::EvaluateOnly, true);
        expect(v.valid, "validator accepts framework_op to evaluate source with existing op_id");
    }

    // --- Resolver unit coverage ---
    {
        PlanStep e1 = evaluateOps("e1", {"r1"}, nlohmann::json::array({
            {{"op", "mul"}, {"args", {12, 7}}, {"id", "product"}},
        }));
        std::string err;
        auto lit = ESO::resolveEffectiveOperations(e1, {}, false, err);
        expect(err.empty() && lit.operations.size() == 1, "resolver literals with bind off");
        expect(!lit.used_binding, "literal resolve does not mark used_binding");
        expect(lit.operand_resolution[0]["source_kind"] == ESO::kKindGoalLiteral,
               "literal source_kind is goal_literal");
    }
    {
        PlanStep e1 = evaluateOps("e1", {"r1"}, nlohmann::json::array({
            {{"op", "mul"}, {"args", {12, 7}}, {"id", "product"}},
        }));
        nlohmann::json e1_result = {
            {"status", "success"},
            {"goal_plan_authorization", {{"authorized", true}, {"policy", "evaluate_only"}}},
            {"data",
             {{"kind", "framework_computation"},
              {"ops",
               nlohmann::json::array(
                   {{{"op", "mul"}, {"args", {12, 7}}, {"id", "product"}, {"result", 84}}})}}},
            {"operand_resolution",
             nlohmann::json::array(
                 {{{"op_id", "product"},
                   {"arg_index", 0},
                   {"source_kind", ESO::kKindGoalLiteral},
                   {"lineage", nlohmann::json::array(
                                   {{{"source_kind", ESO::kKindGoalLiteral}}})}}})},
        };
        ESO::PriorStepView prior;
        prior.step_id = "e1";
        prior.step_type = static_cast<int>(StepType::TOOL);
        prior.tool_name = "evaluate";
        prior.result = e1_result;

        PlanStep e2 = evaluateOps("e2", {"e1"}, nlohmann::json::array({
            {{"op", "eq"},
             {"args", nlohmann::json::array({frameworkRef("e1", "product"), 84})},
             {"id", "equality"}},
        }));
        std::string err;
        auto resolved = ESO::resolveEffectiveOperations(e2, {prior}, true, err);
        expect(err.empty(), "resolver framework_op chain succeeds");
        expect(resolved.used_binding, "chain marks used_binding");
        expect(resolved.operations[0]["args"][0] == 84, "resolved arg is prior result");
        expect(resolved.operand_resolution[0]["source_kind"] == ESO::kKindFrameworkVerified,
               "framework source_kind");
        expect(resolved.operand_resolution[0]["lineage"].is_array()
                   && !resolved.operand_resolution[0]["lineage"].empty(),
               "lineage preserved through chain");
        expect(!resolved.inputs_include_model_extracted,
               "4b.1 chain does not mark model_extracted");
    }
    {
        PlanStep e2 = evaluateOps("e2", {"e1"}, nlohmann::json::array({
            {{"op", "eq"},
             {"args", nlohmann::json::array({frameworkRef("e1", "product"), 84})},
             {"id", "equality"}},
        }));
        std::string err;
        auto missing = ESO::resolveEffectiveOperations(e2, {}, true, err);
        expect(!err.empty() && missing.operations.empty(),
               "resolver fails closed on missing prior");
    }
    {
        PlanStep e2 = evaluateOps("e2", {"e1"}, nlohmann::json::array({
            {{"op", "eq"},
             {"args", nlohmann::json::array({frameworkRef("e1", "missing"), 84})},
             {"id", "equality"}},
        }));
        ESO::PriorStepView prior;
        prior.step_id = "e1";
        prior.step_type = static_cast<int>(StepType::TOOL);
        prior.tool_name = "evaluate";
        prior.result = {
            {"status", "success"},
            {"goal_plan_authorization", {{"authorized", true}, {"policy", "evaluate_only"}}},
            {"data",
             {{"kind", "framework_computation"},
              {"ops",
               nlohmann::json::array(
                   {{{"op", "mul"}, {"args", {12, 7}}, {"id", "product"}, {"result", 84}}})}}},
        };
        std::string err;
        auto miss = ESO::resolveEffectiveOperations(e2, {prior}, true, err);
        expect(!err.empty() && err.find("not found") != std::string::npos,
               "resolver fails on missing op_id");
        expect(miss.operations.empty(), "missing op_id yields empty ops");
    }
    {
        PlanStep e2 = evaluateOps("e2", {"e1"}, nlohmann::json::array({
            {{"op", "eq"},
             {"args", nlohmann::json::array({frameworkRef("e1", "product"), 84})},
             {"id", "equality"}},
        }));
        ESO::PriorStepView prior;
        prior.step_id = "e1";
        prior.step_type = static_cast<int>(StepType::TOOL);
        prior.tool_name = "evaluate";
        prior.result = {
            {"status", "success"},
            {"goal_plan_authorization", {{"authorized", true}, {"policy", "evaluate_only"}}},
            {"data",
             {{"kind", "framework_computation"},
              {"ops",
               nlohmann::json::array({
                   {{"op", "mul"}, {"args", {12, 7}}, {"id", "product"}, {"result", 84}},
                   {{"op", "add"}, {"args", {1, 1}}, {"id", "product"}, {"result", 2}},
               })}}},
        };
        std::string err;
        auto amb = ESO::resolveEffectiveOperations(e2, {prior}, true, err);
        expect(!err.empty() && err.find("ambiguous") != std::string::npos,
               "resolver fails on ambiguous op_id");
        expect(amb.operations.empty(), "ambiguous op_id yields empty ops");
    }
    {
        PlanStep e2 = evaluateOps("e2", {"e1"}, nlohmann::json::array({
            {{"op", "eq"},
             {"args", nlohmann::json::array({frameworkRef("e1", "product"), 84})},
             {"id", "equality"}},
        }));
        ESO::PriorStepView prior;
        prior.step_id = "e1";
        prior.step_type = static_cast<int>(StepType::TOOL);
        prior.tool_name = "evaluate";
        prior.result = {
            {"status", "success"},
            {"data",
             {{"kind", "framework_computation"},
              {"ops",
               nlohmann::json::array(
                   {{{"op", "mul"}, {"args", {12, 7}}, {"id", "product"}, {"result", 84}}})}}},
        };
        std::string err;
        auto unauth = ESO::resolveEffectiveOperations(e2, {prior}, true, err);
        expect(!err.empty() && err.find("authorization") != std::string::npos,
               "resolver rejects unauthorized source");
        expect(unauth.operations.empty(), "unauthorized source yields empty ops");
    }
    {
        PlanStep e2 = evaluateOps("e2", {"bridge"}, nlohmann::json::array({
            {{"op", "eq"},
             {"args", nlohmann::json::array({frameworkRef("bridge", "product"), 84})},
             {"id", "equality"}},
        }));
        ESO::PriorStepView prior;
        prior.step_id = "bridge";
        prior.step_type = static_cast<int>(StepType::LLM);
        prior.tool_name = "";
        prior.result = {{"status", "success"}, {"data", {{"response", "84"}}}};
        std::string err;
        auto wrong = ESO::resolveEffectiveOperations(e2, {prior}, true, err);
        expect(!err.empty(), "resolver rejects non-evaluate source");
        expect(wrong.operations.empty(), "non-evaluate source yields empty ops");
    }
    {
        PlanStep e2 = evaluateOps("e2", {"e1"}, nlohmann::json::array({
            {{"op", "eq"},
             {"args", nlohmann::json::array({frameworkRef("e1", "product"), 84})},
             {"id", "equality"}},
        }));
        ESO::PriorStepView prior;
        prior.step_id = "e1";
        prior.step_type = static_cast<int>(StepType::TOOL);
        prior.tool_name = "evaluate";
        prior.result = {
            {"status", "success"},
            {"goal_plan_authorization", {{"authorized", true}, {"policy", "evaluate_only"}}},
            {"data",
             {{"kind", "framework_computation"},
              {"ops",
               nlohmann::json::array({{{"op", "mul"},
                                       {"args", {12, 7}},
                                       {"id", "product"},
                                       {"result", "eighty-four"}}})}}},
        };
        std::string err;
        auto badType = ESO::resolveEffectiveOperations(e2, {prior}, true, err);
        expect(!err.empty() && err.find("number or boolean") != std::string::npos,
               "resolver rejects invalid result type");
        expect(badType.operations.empty(), "invalid type yields empty ops");
    }
    {
        PlanStep e2 = evaluateOps("e2", {"e1"}, nlohmann::json::array({
            {{"op", "eq"},
             {"args", nlohmann::json::array({frameworkRef("e1", "product"), 84})},
             {"id", "equality"}},
        }));
        ESO::PriorStepView prior;
        prior.step_id = "e1";
        prior.step_type = static_cast<int>(StepType::TOOL);
        prior.tool_name = "evaluate";
        prior.result = {
            {"status", "success"},
            {"goal_plan_authorization", {{"authorized", true}, {"policy", "evaluate_only"}}},
            {"data",
             {{"kind", "framework_computation"},
              {"ops",
               nlohmann::json::array(
                   {{{"op", "mul"}, {"args", {12, 7}}, {"id", "product"}, {"result", 84}}})}}},
        };
        std::string err;
        auto disabled = ESO::resolveEffectiveOperations(e2, {prior}, false, err);
        expect(!err.empty() && err.find("disabled") != std::string::npos,
               "resolver fails closed when binding disabled");
        expect(disabled.operations.empty(), "bind-off ref yields empty ops");
    }

    // --- Workflow E2E: chained evaluate with provenance + EvaluateTool sees literals ---
    {
        const auto root =
            std::filesystem::temp_directory_path() / "thoth_evaluate_operand_binding_tests";
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root);

        Config config;
        config.allow_evaluate_tool_in_plans = true;
        config.allow_evaluate_operand_binding = true;
        auto registry = std::make_shared<ToolRegistry>();
        auto metrics =
            std::make_shared<Thoth::StepMetricsRepository>((root / "metrics.db").string());
        Thoth::WorkflowEngine engine(registry, nullptr, nullptr, metrics);
        engine.setConfig(&config);

        PlanStep e1 = evaluateOps("e1", {"r1"}, nlohmann::json::array({
            {{"op", "mul"}, {"args", {12, 7}}, {"id", "product"}},
        }));
        // Nest under args the way production payloads often do.
        e1.payload = {{"tool", "evaluate"},
                      {"args",
                       {{"operations",
                         nlohmann::json::array(
                             {{{"op", "mul"}, {"args", {12, 7}}, {"id", "product"}}})}}}};

        const auto e1Result = engine.executeStep(e1, "4b1-chain");
        expect(e1Result.success, "E2E e1 literal evaluate succeeds");
        expect(e1Result.data.contains("operand_resolution"),
               "E2E e1 stamps operand_resolution");
        expect(e1Result.data.value("operand_binding_used", true) == false,
               "E2E e1 literal path does not mark binding used");

        PlanStep e2 = evaluateOps("e2", {"e1"}, nlohmann::json::array({
            {{"op", "eq"},
             {"args", nlohmann::json::array({frameworkRef("e1", "product"), 84})},
             {"id", "equality"}},
        }));
        e2.payload = {
            {"tool", "evaluate"},
            {"args",
             {{"operations",
               nlohmann::json::array({{{"op", "eq"},
                                       {"args",
                                        nlohmann::json::array(
                                            {frameworkRef("e1", "product"), 84})},
                                       {"id", "equality"}}})}}}};

        Thoth::StepExecutionContext ctx;
        ctx.prior_steps = {workflowPrior(e1, e1Result)};
        const auto e2Result = engine.executeStep(e2, "4b1-chain", ctx);
        expect(e2Result.success, "E2E e2 framework_op evaluate succeeds");
        expect(e2Result.data.contains("operand_resolution"),
               "E2E e2 stamps operand_resolution");
        expect(e2Result.data.value("operand_binding_used", false),
               "E2E e2 marks operand_binding_used");
        expect(e2Result.data.contains("data") && e2Result.data["data"].contains("ops")
                   && e2Result.data["data"]["ops"][0]["args"][0] == 84
                   && e2Result.data["data"]["ops"][0]["result"] == true,
               "E2E e2 EvaluateTool received resolved literals and compared");
        expect(e2Result.data["operand_resolution"][0]["source_kind"]
                   == ESO::kKindFrameworkVerified,
               "E2E e2 provenance source_kind framework_verified");
        expect(e2Result.data["operand_resolution"][0].contains("lineage"),
               "E2E e2 preserves lineage");

        // Resume: re-resolve from persisted SUCCESS prior without re-running e1.
        const auto e2Resume = engine.executeStep(e2, "4b1-resume", ctx);
        expect(e2Resume.success, "resume re-resolves framework_op from persisted prior");
        expect(e2Resume.data.contains("data") && e2Resume.data["data"]["ops"][0]["result"] == true,
               "resume yields same comparison result");
    }

    // --- Auth: bind ON but evaluate-in-plans OFF → evaluate still denied ---
    {
        const auto root =
            std::filesystem::temp_directory_path() / "thoth_evaluate_operand_binding_auth";
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root);

        Config config;
        config.allow_evaluate_tool_in_plans = false;
        config.allow_evaluate_operand_binding = true;
        auto registry = std::make_shared<ToolRegistry>();
        auto metrics =
            std::make_shared<Thoth::StepMetricsRepository>((root / "metrics.db").string());
        Thoth::WorkflowEngine engine(registry, nullptr, nullptr, metrics);
        engine.setConfig(&config);

        PlanStep e1 = evaluateOps("e1", {"r1"}, nlohmann::json::array({
            {{"op", "mul"}, {"args", {12, 7}}, {"id", "product"}},
        }));
        e1.payload = {{"tool", "evaluate"},
                      {"args",
                       {{"operations",
                         nlohmann::json::array(
                             {{{"op", "mul"}, {"args", {12, 7}}, {"id", "product"}}})}}}};
        const auto denied = engine.executeStep(e1, "4b1-auth");
        expect(!denied.success, "bind-on without evaluate-in-plans still denies evaluate");
        expect(denied.error_message.find("not authorized") != std::string::npos
                   || (denied.data.contains("error_message")
                       && denied.data["error_message"].get<std::string>().find("not authorized")
                           != std::string::npos),
               "deny reason mentions not authorized");
    }

    // --- Direct EvaluateTool: framework_op still rejected; batch_op single-pass OK ---
    {
        EvaluateTool tool;
        nlohmann::json withRef = {
            {"operations",
             nlohmann::json::array({{{"op", "eq"},
                                     {"args", nlohmann::json::array({frameworkRef("e1", "product"),
                                                                     84})},
                                     {"id", "equality"}}})}};
        const auto out = tool.execute(withRef);
        expect(out.value("status", "") == "error",
               "EvaluateTool rejects framework_op refs (cross-step only via resolver)");
    }

    // --- Named intra-batch batch_op (Stage 1) ---
    {
        Plan plan;
        plan.plan_id = "4b1-batch-ok";
        plan.goal = "g";
        auto e1 = evaluateOps("e1", {"r1"}, nlohmann::json::array({
            {{"op", "mul"}, {"args", {12, 7}}, {"id", "product"}},
            {{"op", "ge"},
             {"args", nlohmann::json::array({batchRef("product"), 90})},
             {"id", "meets_floor"}},
        }));
        plan.steps = {retrieval("r1", "q"), e1, llm("s1", {"r1", "e1"})};
        const auto v = PlanValidator::validateAndRepair(plan, ToolPlanPolicy::EvaluateOnly, true);
        expect(v.valid, "validator accepts named batch_op to earlier op_id");
    }
    {
        Plan plan;
        plan.plan_id = "4b1-batch-forward";
        plan.goal = "g";
        auto e1 = evaluateOps("e1", {"r1"}, nlohmann::json::array({
            {{"op", "ge"},
             {"args", nlohmann::json::array({batchRef("product"), 90})},
             {"id", "meets_floor"}},
            {{"op", "mul"}, {"args", {12, 7}}, {"id", "product"}},
        }));
        plan.steps = {retrieval("r1", "q"), e1, llm("s1", {"r1", "e1"})};
        const auto v = PlanValidator::validateAndRepair(plan, ToolPlanPolicy::EvaluateOnly, true);
        expect(!v.valid && v.reason.find("earlier") != std::string::npos,
               "validator rejects forward batch_op");
    }
    {
        Plan plan;
        plan.plan_id = "4b1-batch-dup";
        plan.goal = "g";
        auto e1 = evaluateOps("e1", {"r1"}, nlohmann::json::array({
            {{"op", "add"}, {"args", {1, 2}}, {"id", "x"}},
            {{"op", "mul"}, {"args", {3, 4}}, {"id", "x"}},
        }));
        plan.steps = {retrieval("r1", "q"), e1, llm("s1", {"r1", "e1"})};
        const auto v = PlanValidator::validateAndRepair(plan, ToolPlanPolicy::EvaluateOnly, true);
        expect(!v.valid && v.reason.find("duplicate") != std::string::npos,
               "validator rejects duplicate operation ids");
    }
    {
        Plan plan;
        plan.plan_id = "4b1-batch-missing";
        plan.goal = "g";
        auto e1 = evaluateOps("e1", {"r1"}, nlohmann::json::array({
            {{"op", "add"}, {"args", {1, 2}}, {"id", "a"}},
            {{"op", "mul"},
             {"args", nlohmann::json::array({batchRef("nope"), 3})},
             {"id", "b"}},
        }));
        plan.steps = {retrieval("r1", "q"), e1, llm("s1", {"r1", "e1"})};
        const auto v = PlanValidator::validateAndRepair(plan, ToolPlanPolicy::EvaluateOnly, true);
        expect(!v.valid && v.reason.find("batch_op") != std::string::npos,
               "validator rejects missing batch_op target");
    }
    {
        PlanStep e1 = evaluateOps("e1", {"r1"}, nlohmann::json::array({
            {{"op", "mul"}, {"args", {12, 7}}, {"id", "product"}},
            {{"op", "ge"},
             {"args", nlohmann::json::array({batchRef("product"), 90})},
             {"id", "meets_floor"}},
        }));
        std::string err;
        auto resolved = ESO::resolveEffectiveOperations(e1, {}, true, err);
        expect(err.empty(), "resolver passes through batch_op");
        expect(resolved.used_binding, "batch_op marks used_binding");
        expect(resolved.operations[1]["args"][0].is_object()
                   && resolved.operations[1]["args"][0]["kind"] == "batch_op",
               "batch_op not pre-evaluated to literal in resolver");
        expect(resolved.operand_resolution[2]["source_kind"] == ESO::kKindIntraBatch,
               "batch_op provenance source_kind intra_batch");
    }
    {
        PlanStep e1 = evaluateOps("e1", {"r1"}, nlohmann::json::array({
            {{"op", "mul"}, {"args", {12, 7}}, {"id", "product"}},
            {{"op", "ge"},
             {"args", nlohmann::json::array({batchRef("product"), 90})},
             {"id", "meets_floor"}},
        }));
        std::string err;
        auto disabled = ESO::resolveEffectiveOperations(e1, {}, false, err);
        expect(!err.empty() && err.find("disabled") != std::string::npos,
               "resolver rejects batch_op when binding disabled");
        expect(disabled.operations.empty(), "bind-off batch_op yields empty ops");
    }
    {
        const auto root =
            std::filesystem::temp_directory_path() / "thoth_evaluate_batch_op_e2e";
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root);

        Config config;
        config.allow_evaluate_tool_in_plans = true;
        config.allow_evaluate_operand_binding = true;
        auto registry = std::make_shared<ToolRegistry>();
        auto metrics =
            std::make_shared<Thoth::StepMetricsRepository>((root / "metrics.db").string());
        Thoth::WorkflowEngine engine(registry, nullptr, nullptr, metrics);
        engine.setConfig(&config);

        PlanStep e1 = evaluateOps("e1", {"r1"}, nlohmann::json::array({
            {{"op", "mul"}, {"args", {12, 7}}, {"id", "product"}},
            {{"op", "ge"},
             {"args", nlohmann::json::array({batchRef("product"), 80})},
             {"id", "meets_floor"}},
        }));
        const auto result = engine.executeStep(e1, "4b1-batch");
        expect(result.success, "E2E batch_op evaluate succeeds");
        expect(result.data.value("operand_binding_used", false),
               "E2E batch_op marks operand_binding_used");
        expect(result.data.contains("data") && result.data["data"]["ops"].size() == 2
                   && result.data["data"]["ops"][0]["result"] == 84
                   && result.data["data"]["ops"][1]["args"][0] == 84
                   && result.data["data"]["ops"][1]["result"] == true,
               "E2E batch_op single-pass results (mul then ge)");
        expect(result.data.contains("operand_resolution")
                   && result.data["operand_resolution"].is_array(),
               "E2E batch_op stamps operand_resolution");
        bool found_intra = false;
        for (const auto& entry : result.data["operand_resolution"]) {
            if (entry.is_object() && entry.value("source_kind", "") == ESO::kKindIntraBatch) {
                found_intra = true;
                expect(entry.contains("value") && entry["value"] == 84,
                       "E2E intra-batch provenance value filled after tool");
            }
        }
        expect(found_intra, "E2E intra-batch provenance present");
    }
    {
        EvaluateTool tool;
        const auto bypass = tool.execute(nlohmann::json{
            {"operations",
             nlohmann::json::array({
                 {{"op", "add"}, {"args", {1, 2}}, {"id", "a"}},
                 {{"op", "mul"},
                  {"args", nlohmann::json::array({batchRef("a"), 3})},
                  {"id", "b"}},
             })}});
        expect(bypass.value("status", "") == "error",
               "direct EvaluateTool rejects batch_op without allow_intra_batch_refs");
        expect(bypass.value("error_message", "").find("allow_intra_batch_refs")
                   != std::string::npos,
               "bypass denial mentions allow_intra_batch_refs");
        expect(!bypass.contains("goal_plan_authorization"),
               "direct bypass failure has no goal_plan_authorization");
        expect(!bypass["data"].contains("ops"),
               "direct bypass failure exposes no ops array");

        Config registry_cfg;
        ToolRegistry::instance().setConfig(&registry_cfg);
        const auto reg_bypass = ToolRegistry::instance().executeTool(
            "evaluate",
            nlohmann::json{
                {"operations",
                 nlohmann::json::array({
                     {{"op", "add"}, {"args", {1, 2}}, {"id", "a"}},
                     {{"op", "mul"},
                      {"args", nlohmann::json::array({batchRef("a"), 3})},
                      {"id", "b"}},
                 })}});
        expect(reg_bypass.value("status", "") == "error",
               "direct registry executeTool cannot bypass default-off batch_op policy");

        const auto ok = tool.execute(nlohmann::json{
            {"allow_intra_batch_refs", true},
            {"operations",
             nlohmann::json::array({
                 {{"op", "add"}, {"args", {96, 28}}, {"id", "after_in"}},
                 {{"op", "sub"},
                  {"args", nlohmann::json::array({batchRef("after_in"), 40})},
                  {"id", "after_out"}},
                 {{"op", "div"},
                  {"args", nlohmann::json::array({batchRef("after_out"), 9})},
                  {"id", "full_pallets"}},
             })}});
        expect(ok.value("status", "") == "success", "EvaluateTool batch_op chain success");
        expect(ok["data"]["ops"][2]["result"].get<double>() == (84.0 / 9.0),
               "EvaluateTool batch_op IEEE-754 div 84/9");

        const auto fwd = tool.execute(nlohmann::json{
            {"allow_intra_batch_refs", true},
            {"operations",
             nlohmann::json::array({
                 {{"op", "mul"},
                  {"args", nlohmann::json::array({batchRef("later"), 2})},
                  {"id", "early"}},
                 {{"op", "add"}, {"args", {1, 1}}, {"id", "later"}},
             })}});
        expect(fwd.value("status", "") == "error", "EvaluateTool rejects forward batch_op");
        expect(!fwd["data"].contains("ops"), "forward failure exposes no partial ops");

        const auto mid_fail = tool.execute(nlohmann::json{
            {"allow_intra_batch_refs", true},
            {"operations",
             nlohmann::json::array({
                 {{"op", "add"}, {"args", {2, 3}}, {"id", "sum"}},
                 {{"op", "div"},
                  {"args", nlohmann::json::array({batchRef("sum"), 0})},
                  {"id", "boom"}},
             })}});
        expect(mid_fail.value("status", "") == "error",
               "later batch_op failure fails atomically");
        expect(!mid_fail["data"].contains("ops"),
               "later failure exposes no partial successful ops");
        expect(!mid_fail.contains("goal_plan_authorization"),
               "tool-level failure has no authorization provenance");

        const auto dup = tool.execute(nlohmann::json{
            {"allow_intra_batch_refs", true},
            {"operations",
             nlohmann::json::array({
                 {{"op", "add"}, {"args", {1, 1}}, {"id", "x"}},
                 {{"op", "add"}, {"args", {2, 2}}, {"id", "x"}},
             })}});
        expect(dup.value("status", "") == "error", "EvaluateTool rejects duplicate ids");
    }
    {
        // Workflow mid-batch failure: no auth stamp / no partial ops delivery.
        const auto root =
            std::filesystem::temp_directory_path() / "thoth_evaluate_batch_op_atomic";
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root);
        Config config;
        config.allow_evaluate_tool_in_plans = true;
        config.allow_evaluate_operand_binding = true;
        auto registry = std::make_shared<ToolRegistry>();
        auto metrics =
            std::make_shared<Thoth::StepMetricsRepository>((root / "metrics.db").string());
        Thoth::WorkflowEngine engine(registry, nullptr, nullptr, metrics);
        engine.setConfig(&config);
        PlanStep e1 = evaluateOps("e1", {"r1"}, nlohmann::json::array({
            {{"op", "add"}, {"args", {2, 3}}, {"id", "sum"}},
            {{"op", "div"},
             {"args", nlohmann::json::array({batchRef("sum"), 0})},
             {"id", "boom"}},
        }));
        const auto failed = engine.executeStep(e1, "4b1-batch-atomic");
        expect(!failed.success, "workflow batch_op mid failure fails step");
        expect(!failed.data.contains("goal_plan_authorization"),
               "workflow mid failure does not stamp goal_plan_authorization");
        expect(!(failed.data.contains("data") && failed.data["data"].contains("ops")),
               "workflow mid failure does not expose partial ops");
    }

    if (g_failures != 0) {
        std::cerr << g_failures << " Stage 4b.1 evaluate operand binding test(s) failed\n";
        return 1;
    }
    std::cout << "All Stage 4b.1 evaluate operand binding tests passed\n";
    return 0;
}
