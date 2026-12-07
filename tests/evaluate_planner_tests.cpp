/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — Stage 4a evaluate planner advertising / dependency wiring tests
 *
 * Licensed under the MIT License (see LICENSE in the project root)
 */

#include "embedding_engine.h"
#include "index_manager.h"
#include "llm_planner.h"
#include "memory.h"
#include "plan.h"
#include "plan_validator.h"
#include "prompt_factory.h"
#include "rag.h"
#include "tools.h"

#include <algorithm>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>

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

PlanStep evaluateLiteral(const std::string& id, const std::vector<std::string>& deps) {
    PlanStep step;
    step.step_id = id;
    step.description = "compute";
    step.type = StepType::TOOL;
    step.depends_on = deps;
    // Match WorkflowEngine flatten shape: operations at payload top-level.
    nlohmann::json op = {{"op", "mul"}, {"args", nlohmann::json::array({12, 7})}};
    step.payload = {{"tool", "evaluate"}, {"operations", nlohmann::json::array({op})}};
    return step;
}

std::shared_ptr<PromptFactory> makeFactory() {
    static int n = 0;
    Config cfg;
    cfg.database_path =
        (std::filesystem::temp_directory_path() / ("thoth_s4a_planner_" + std::to_string(++n) + ".db"))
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

    auto factory = makeFactory();

    // --- Prompt gating ---
    {
        const std::string off = factory->buildPlanPrompt("Find the note", "", "", nullptr);
        expect(off.find("Do not emit TOOL steps.") != std::string::npos,
               "flag-off generation forbids TOOL");
        expect(off.find("\"tool\":\"evaluate\"") == std::string::npos,
               "flag-off generation schema omits evaluate");

        const std::string on = factory->buildPlanPrompt(
            "Compute 12*7 from the goal", "", "", nullptr, "", "", ToolPlanPolicy::EvaluateOnly);
        expect(on.find("The only allowed TOOL is evaluate") != std::string::npos,
               "EvaluateOnly generation allows evaluate only");
        expect(on.find("Do not emit TOOL steps.") == std::string::npos,
               "EvaluateOnly generation does not blanket-forbid TOOL");
        expect(on.find("\"tool\":\"evaluate\"") != std::string::npos,
               "EvaluateOnly generation schema includes evaluate");
        expect(on.find("literal JSON number/boolean") != std::string::npos
                   || on.find("JSON numbers/booleans") != std::string::npos,
               "EvaluateOnly generation requires literal operands");
        expect(on.find("consuming LLM step must list the evaluate step_id") != std::string::npos,
               "EvaluateOnly generation requires consumer depends_on");
    }
    {
        const std::string off = factory->buildRevisionPrompt("goal", "{}", "{}", nullptr);
        expect(off.find("Do not emit TOOL steps.") != std::string::npos,
               "flag-off revision forbids TOOL");

        const std::string on = factory->buildRevisionPrompt(
            "goal", "{}", "{}", nullptr, ToolPlanPolicy::EvaluateOnly);
        expect(on.find("The only allowed TOOL is evaluate") != std::string::npos,
               "EvaluateOnly revision allows evaluate only");
        expect(on.find("\"tool\":\"evaluate\"") != std::string::npos,
               "EvaluateOnly revision schema includes evaluate");
    }
    {
        const std::string offRetry = Thoth::buildPlannerRetryPrompt(
            "BASE", "bad", "", Thoth::PlannerFailureClass::Length, ToolPlanPolicy::None);
        expect(offRetry.find("Do not emit TOOL or NODE steps") != std::string::npos,
               "flag-off length retry forbids TOOL");

        const std::string onRetry = Thoth::buildPlannerRetryPrompt(
            "BASE", "bad", "", Thoth::PlannerFailureClass::Schema, ToolPlanPolicy::EvaluateOnly);
        expect(onRetry.find("evaluate TOOL steps") != std::string::npos,
               "EvaluateOnly schema retry mentions evaluate");
        expect(onRetry.find("must use literal operands") != std::string::npos,
               "EvaluateOnly schema retry (binding off) requires literal operands");
        expect(onRetry.find("framework_op") == std::string::npos,
               "EvaluateOnly schema retry (binding off) omits framework_op");
        expect(onRetry.find("Do not emit other TOOL or NODE steps") != std::string::npos,
               "EvaluateOnly schema retry forbids other tools");
        expect(onRetry.find("Do not emit TOOL or NODE steps. Do not repeat") == std::string::npos,
               "EvaluateOnly schema retry does not use blanket TOOL forbid");
    }

    // --- Dependency wiring ---
    {
        Plan plan;
        plan.plan_id = "s4a-wire";
        plan.goal = "12 times 7";
        plan.steps = {retrieval("r1", "q"), evaluateLiteral("e1", {"r1"}), llm("s1", {"r1"})};
        const auto v = PlanValidator::validateAndRepair(plan, ToolPlanPolicy::EvaluateOnly);
        expect(v.valid, "validator wires missing evaluate into LLM depends_on");
        expect(v.depends_on_repaired, "depends_on_repaired set when evaluate wired");
        const auto& deps = plan.steps.back().depends_on;
        expect(std::find(deps.begin(), deps.end(), "e1") != deps.end(),
               "consuming LLM lists evaluate after repair");
    }
    {
        Plan plan;
        plan.plan_id = "s4a-already";
        plan.goal = "12 times 7";
        plan.steps = {
            retrieval("r1", "q"),
            evaluateLiteral("e1", {"r1"}),
            llm("s1", {"r1", "e1"})};
        const auto v = PlanValidator::validateAndRepair(plan, ToolPlanPolicy::EvaluateOnly);
        expect(v.valid, "validator accepts plan that already lists evaluate");
        expect(!v.depends_on_repaired, "no repair when evaluate already consumed");
    }
    {
        Plan plan;
        plan.plan_id = "s4a-no-consumer";
        plan.goal = "12 times 7";
        plan.steps = {retrieval("r1", "q"), llm("s1", {"r1"}), evaluateLiteral("e1", {"r1"})};
        const auto v = PlanValidator::validateAndRepair(plan, ToolPlanPolicy::EvaluateOnly);
        expect(!v.valid, "evaluate after final LLM rejected");
        expect(v.reason.find("must precede a consuming LLM") != std::string::npos,
               "evaluate-without-consumer reason");
    }
    {
        Plan plan;
        plan.plan_id = "s4a-nonliteral";
        plan.goal = "g";
        PlanStep bad = evaluateLiteral("e1", {"r1"});
        nlohmann::json bad_op = {
            {"op", "add"},
            {"args", nlohmann::json::array({nlohmann::json::object({{"from_step", "r1"}})})}};
        bad.payload["operations"] = nlohmann::json::array({bad_op});
        plan.steps = {retrieval("r1", "q"), bad, llm("s1", {"r1", "e1"})};
        const auto v = PlanValidator::validateAndRepair(plan, ToolPlanPolicy::EvaluateOnly);
        expect(!v.valid, "non-literal operand refs rejected");
        expect(v.reason.find("literal") != std::string::npos
                   || v.reason.find("JSON numbers or booleans") != std::string::npos,
               "non-literal reason mentions literals");
    }

    // --- Post-wiring cycle / unknown revalidation ---
    {
        // Confirmed Stage 4a defect class: evaluate forward-depends on later LLM;
        // wiring appends evaluate onto that LLM → cycle. Must fail closed.
        Plan plan;
        plan.plan_id = "s4a-eval-cycle";
        plan.goal = "12 times 7";
        PlanStep e1 = evaluateLiteral("e1", {"s1"});
        PlanStep s1 = llm("s1", {"r1"});
        plan.steps = {retrieval("r1", "q"), e1, s1};
        const auto v = PlanValidator::validateAndRepair(plan, ToolPlanPolicy::EvaluateOnly);
        expect(!v.valid, "evaluate forward-dep + consumer wiring rejects cycle");
        expect(v.reason.find("Dependency cycle") != std::string::npos,
               "evaluate cycle reason is Dependency cycle");
    }
    {
        // Same class under preceding-LLM wiring (policy None): mid step forward-depends
        // on a later LLM with empty depends_on; repair fills all preceding → cycle.
        Plan plan;
        plan.plan_id = "s4a-preceding-llm-cycle";
        plan.goal = "g";
        PlanStep mid = retrieval("r2", "follow-up");
        mid.depends_on = {"s1"};
        PlanStep s1 = llm("s1", {});
        plan.steps = {retrieval("r1", "q"), mid, s1};
        const auto v = PlanValidator::validateAndRepair(plan, ToolPlanPolicy::None);
        expect(!v.valid, "preceding-LLM wiring of forward-dep rejects cycle");
        expect(v.reason.find("Dependency cycle") != std::string::npos,
               "preceding-LLM cycle reason is Dependency cycle");
    }
    {
        // Valid evaluate repair still accepted: explicit forward-free deps, missing
        // consumer link only — wiring appends without creating a cycle.
        Plan plan;
        plan.plan_id = "s4a-valid-repair";
        plan.goal = "12 times 7";
        plan.steps = {
            retrieval("r1", "q"),
            evaluateLiteral("e1", {"r1"}),
            llm("s1", {"r1"})};
        const auto v = PlanValidator::validateAndRepair(plan, ToolPlanPolicy::EvaluateOnly);
        expect(v.valid, "valid evaluate dependency repair still accepted");
        expect(v.depends_on_repaired, "valid repair still marks depends_on_repaired");
        const auto& deps = plan.steps.back().depends_on;
        expect(std::find(deps.begin(), deps.end(), "r1") != deps.end(),
               "valid repair preserves existing retrieval dependency");
        expect(std::find(deps.begin(), deps.end(), "e1") != deps.end(),
               "valid repair appends evaluate dependency");
    }
    {
        // Forward depends_on to a later LLM is still allowed when it does not cycle
        // after wiring (later LLM has an explicit list, so preceding repair is skipped).
        Plan plan;
        plan.plan_id = "s4a-forward-ok";
        plan.goal = "g";
        PlanStep early = llm("early", {"s1"});
        PlanStep s1 = llm("s1", {"r1"});
        plan.steps = {retrieval("r1", "q"), early, s1};
        const auto v = PlanValidator::validateAndRepair(plan, ToolPlanPolicy::None);
        expect(v.valid, "non-cyclic forward depends_on still accepted");
        expect(!v.depends_on_repaired, "explicit later LLM deps skip preceding repair");
        expect(plan.steps[1].depends_on.size() == 1 && plan.steps[1].depends_on[0] == "s1",
               "forward edge preserved on early LLM");
        expect(plan.steps[2].depends_on.size() == 1 && plan.steps[2].depends_on[0] == "r1",
               "later LLM explicit deps preserved");
    }

    // --- Chat / Slice C advertising unchanged ---
    {
        expect(!ToolRegistry::isPromptAdvertised("evaluate"),
               "evaluate still excluded from prompt/capability advertising");
        bool found = false;
        for (const ITool* t : ToolRegistry::instance().getPromptAdvertisedTools()) {
            if (t && t->name() == "evaluate") {
                found = true;
            }
        }
        expect(!found, "getPromptAdvertisedTools excludes evaluate");
    }

    if (g_failures != 0) {
        std::cerr << g_failures << " Stage 4a planner test(s) failed\n";
        return 1;
    }
    std::cout << "All Stage 4a evaluate planner tests passed\n";
    return 0;
}
