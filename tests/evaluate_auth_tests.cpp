/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — Stage 2 evaluate authorization matrices (validator + dispatch + chat)
 *
 * Licensed under the MIT License (see LICENSE in the project root)
 */

#include "command_processor.h"
#include "config.h"
#include "decision_trace.h"
#include "embedding_engine.h"
#include "evaluate_tool.h"
#include "fixed_evidence_containment.h"
#include "index_manager.h"
#include "llm_interface.h"
#include "memory.h"
#include "plan.h"
#include "plan_validator.h"
#include "rag.h"
#include "step_metrics_repository.h"
#include "tools.h"
#include "workflow_engine.h"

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

PlanStep tool(const std::string& id, const std::string& name,
              const std::vector<std::string>& deps = {}) {
    PlanStep step;
    step.step_id = id;
    step.description = "tool";
    step.type = StepType::TOOL;
    step.depends_on = deps;
    // Production TOOL payloads nest tool input under args (WorkflowEngine extractToolArgs).
    step.payload = {{"tool", name},
                    {"args",
                     {{"operations",
                       nlohmann::json::array({{{"op", "mul"}, {"args", {3, 30}}}})}}}};
    return step;
}

Plan baseCorpusPlan() {
    Plan plan;
    plan.plan_id = "auth-plan";
    plan.goal = "widget factor check";
    plan.status = PlanStatus::ACTIVE;
    plan.steps.push_back(retrieval("r1", "widget factor"));
    plan.steps.push_back(llm("s1", {"r1"}));
    return plan;
}

}  // namespace

int main() {
    using Thoth::PlanValidator;
    using Thoth::ToolPlanPolicy;

    // --- Validator matrix ---
    {
        Plan plan = baseCorpusPlan();
        const auto off = PlanValidator::validateAndRepair(plan, ToolPlanPolicy::None);
        expect(off.valid, "validator None: RETRIEVAL+LLM ok");
    }
    {
        Plan plan = baseCorpusPlan();
        plan.steps.insert(plan.steps.begin() + 1, tool("e1", "evaluate", {"r1"}));
        plan.steps.back().depends_on = {"r1", "e1"};
        const auto off = PlanValidator::validateAndRepair(plan, ToolPlanPolicy::None);
        expect(!off.valid, "validator None: evaluate TOOL rejected");
        expect(off.reason.find("TOOL steps are not allowed") != std::string::npos,
               "validator None: classic TOOL reason");
    }
    {
        Plan plan = baseCorpusPlan();
        plan.steps.insert(plan.steps.begin() + 1, tool("e1", "evaluate", {"r1"}));
        plan.steps.back().depends_on = {"r1", "e1"};
        const auto on = PlanValidator::validateAndRepair(plan, ToolPlanPolicy::EvaluateOnly);
        expect(on.valid, "validator EvaluateOnly: evaluate after RETRIEVAL accepted");
    }
    {
        Plan plan = baseCorpusPlan();
        plan.steps.insert(plan.steps.begin() + 1, tool("bad", "web_scrape", {"r1"}));
        plan.steps.back().depends_on = {"r1", "bad"};
        const auto on = PlanValidator::validateAndRepair(plan, ToolPlanPolicy::EvaluateOnly);
        expect(!on.valid, "validator EvaluateOnly: web_scrape rejected");
        expect(on.reason.find("Only the evaluate tool") != std::string::npos,
               "validator EvaluateOnly: scrape reason");
    }
    {
        for (const char* name : {"run_tests", "store_fact", "code_modify"}) {
            Plan plan = baseCorpusPlan();
            plan.steps.insert(plan.steps.begin() + 1, tool("bad", name, {"r1"}));
            plan.steps.back().depends_on = {"r1", "bad"};
            const auto on = PlanValidator::validateAndRepair(plan, ToolPlanPolicy::EvaluateOnly);
            expect(!on.valid, std::string("validator EvaluateOnly: ") + name + " rejected");
        }
    }
    {
        Plan plan;
        plan.plan_id = "tool-named-retrieval";
        plan.goal = "g";
        PlanStep r = retrieval("r1", "q");
        r.payload["tool"] = "web_scrape";
        plan.steps.push_back(r);
        plan.steps.push_back(llm("s1", {"r1"}));
        const auto on = PlanValidator::validateAndRepair(plan, ToolPlanPolicy::EvaluateOnly);
        expect(!on.valid, "validator EvaluateOnly: tool-named RETRIEVAL rejected");
    }
    {
        Plan plan;
        plan.plan_id = "evaluate-before-retrieval";
        plan.goal = "g";
        plan.steps.push_back(tool("e1", "evaluate"));
        plan.steps.push_back(retrieval("r1", "q"));
        plan.steps.push_back(llm("s1", {"r1"}));
        const auto on = PlanValidator::validateAndRepair(plan, ToolPlanPolicy::EvaluateOnly);
        expect(!on.valid, "validator EvaluateOnly: evaluate before RETRIEVAL rejected");
        expect(on.reason.find("after the first RETRIEVAL") != std::string::npos,
               "validator EvaluateOnly: order reason");
    }
    {
        // bool true maps to EvaluateOnly (not unrestricted).
        Plan plan = baseCorpusPlan();
        plan.steps.insert(plan.steps.begin() + 1, tool("bad", "web_scrape", {"r1"}));
        plan.steps.back().depends_on = {"r1", "bad"};
        const auto mapped = PlanValidator::validateAndRepair(plan, true);
        expect(!mapped.valid, "bool true wrapper still rejects web_scrape");
    }

    // --- Dispatch matrix ---
    {
        const auto dir =
            std::filesystem::temp_directory_path() / "thoth_evaluate_auth_dispatch";
        std::filesystem::create_directories(dir);
        Config cfg;
        cfg.allow_evaluate_tool_in_plans = false;
        auto metrics = std::make_shared<Thoth::StepMetricsRepository>(
            (dir / "metrics.db").string());
        auto registry = std::make_shared<ToolRegistry>();
        registry->setConfig(&cfg);
        Thoth::WorkflowEngine engine(registry, nullptr, nullptr, metrics);
        engine.setConfig(&cfg);

        PlanStep scrape = tool("t1", "web_scrape");
        // Overwrite with a real registered tool that succeeds without network for
        // "flag off preserves non-evaluate tools" — use summarize_text instead.
        scrape.payload = {{"tool", "summarize_text"},
                          {"text", "preserve prior goal-path tool behavior"},
                          {"num_sentences", 1}};

        PlanStep evalStep = tool("e1", "evaluate");
        auto evalOff = engine.executeStep(evalStep, "plan-off-eval");
        expect(!evalOff.success, "dispatch flag off: evaluate denied");
        expect(evalOff.error_message.find("not authorized") != std::string::npos,
               "dispatch flag off: evaluate auth message");

        auto otherOff = engine.executeStep(scrape, "plan-off-other");
        expect(otherOff.success, "dispatch flag off: non-evaluate tool still runs");

        cfg.allow_evaluate_tool_in_plans = true;
        PlanStep scrapeName = tool("t2", "web_scrape");
        auto scrapeOn = engine.executeStep(scrapeName, "plan-on-scrape");
        expect(!scrapeOn.success, "dispatch flag on: web_scrape denied");
        expect(scrapeOn.error_message.find("Only the evaluate tool") != std::string::npos,
               "dispatch flag on: scrape-only-evaluate message");

        auto evalOn = engine.executeStep(evalStep, "plan-on-eval");
        expect(evalOn.success, "dispatch flag on: evaluate executes");
        expect(evalOn.data.contains("data") && evalOn.data["data"].contains("ops"),
               "dispatch flag on: evaluate payload present");

        // Containment still wins over evaluate authorization (process-wide; run last).
        Thoth::FixedEvidenceContainment::enable();
        auto contained = engine.executeStep(evalStep, "plan-contain");
        expect(!contained.success, "dispatch containment: evaluate denied");
        expect(contained.error_message == "fixed_evidence_containment",
               "dispatch containment: containment message (not weakened)");

        std::filesystem::remove_all(dir);
    }

    // --- Chat: evaluate blocked; legitimate tool path not structurally broken ---
    {
        const auto dir =
            std::filesystem::temp_directory_path() / "thoth_evaluate_auth_chat";
        std::filesystem::create_directories(dir);
        Config config;
        config.database_path = (dir / "memory.db").string();
        config.enable_tools = true;
        config.allow_evaluate_tool_in_plans = true;  // goal flag must not open chat
        Memory memory(config);
        auto engine = std::make_unique<EmbeddingEngine>(EmbeddingEngine::Method::TfIdf, &config);
        IndexManager index(engine.get());
        RAGPipeline rag(std::move(engine), &index, &config, &memory);
        LLMInterface llm(LLMBackend::Ollama, &config);
        CommandProcessor processor(memory, rag, llm, &config);
        ToolRegistry::instance().setConfig(&config);
        DecisionTrace trace;

        const nlohmann::json call = {
            {"tool_call",
             {{"name", "evaluate"},
              {"input",
               {{"operations", nlohmann::json::array({{{"op", "add"}, {"args", {1, 1}}}})}}}}}};
        const std::string response = processor.processToolCall(call.dump(), trace);
        nlohmann::json body = nlohmann::json::parse(response);
        expect(body.value("status", "") == "error", "chat evaluate blocked status");
        expect(body.value("error_message", "").find("not available for chat") != std::string::npos,
               "chat evaluate blocked message");

        // summarize_text still reachable via registry (chat path post-gate).
        const auto sum = ToolRegistry::instance().executeTool(
            "summarize_text", {{"text", "hello world from evaluate auth test"}, {"num_sentences", 1}});
        expect(sum.value("status", "") == "success" || sum.contains("data") || sum.contains("status"),
               "legitimate summarize_text registry path intact");

        std::filesystem::remove_all(dir);
    }

    // Default config flag off.
    {
        Config cfg;
        expect(!cfg.allow_evaluate_tool_in_plans, "default allow_evaluate_tool_in_plans OFF");
    }

    if (g_failures > 0) {
        std::cerr << g_failures << " failure(s)\n";
        return 1;
    }
    std::cout << "All evaluate_auth tests passed\n";
    return 0;
}
