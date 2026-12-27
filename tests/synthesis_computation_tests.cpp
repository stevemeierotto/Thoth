/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — Stage 3 dependency-scoped framework-computation delivery
 *
 * Licensed under the MIT License (see LICENSE in the project root)
 */

#include "config.h"
#include "evaluate_tool.h"
#include "plan.h"
#include "step_metrics_repository.h"
#include "tools.h"
#include "workflow_engine.h"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>

namespace {

struct WorkspaceEnvGuard {
    const char* prev_workspace = nullptr;
    const char* prev_logs = nullptr;
    explicit WorkspaceEnvGuard(const std::filesystem::path& root) {
        prev_workspace = std::getenv("THOTH_WORKSPACE_PATH");
        prev_logs = std::getenv("THOTH_LOGS_PATH");
        const auto workspace = root / "workspace";
        const auto logs = root / "logs";
        std::filesystem::create_directories(workspace);
        std::filesystem::create_directories(logs);
        setenv("THOTH_WORKSPACE_PATH", workspace.c_str(), 1);
        setenv("THOTH_LOGS_PATH", logs.c_str(), 1);
    }
    ~WorkspaceEnvGuard() {
        restore("THOTH_WORKSPACE_PATH", prev_workspace);
        restore("THOTH_LOGS_PATH", prev_logs);
    }
    static void restore(const char* key, const char* value) {
        if (value) {
            setenv(key, value, 1);
        } else {
            unsetenv(key);
        }
    }
};

}  // namespace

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

PlanStep evaluateStep(const std::string& id, const nlohmann::json& operations) {
    PlanStep step;
    step.step_id = id;
    step.type = StepType::TOOL;
    step.description = "deterministic computation";
    step.depends_on = {"retrieve"};
    step.payload = {
        {"tool", "evaluate"},
        {"args", {{"operations", operations}}},
    };
    return step;
}

Thoth::PriorStepContext retrievalPrior() {
    Thoth::PriorStepContext prior;
    prior.step_id = "retrieve";
    prior.step_type = static_cast<int>(StepType::RETRIEVAL);
    prior.description = "retrieve evidence";
    prior.result = {
        {"status", "success"},
        {"data",
         {{"chunks",
           nlohmann::json::array(
               {{{"file", "facts.md"}, {"content", "The supplied figures are 3 and 30."}}})}}},
    };
    return prior;
}

Thoth::PriorStepContext toolPrior(const PlanStep& step, const Thoth::StepResult& result) {
    Thoth::PriorStepContext prior;
    prior.step_id = step.step_id;
    prior.step_type = static_cast<int>(StepType::TOOL);
    prior.description = step.description;
    prior.result = result.data;
    prior.depends_on = step.depends_on;
    prior.tool_name = "evaluate";
    return prior;
}

Thoth::PriorStepContext bridgePrior() {
    Thoth::PriorStepContext prior;
    prior.step_id = "bridge";
    prior.step_type = static_cast<int>(StepType::LLM);
    prior.description = "bridge reasoning";
    prior.result = {
        {"status", "success"},
        {"data", {{"response", "Use the dependent framework computation."}}},
    };
    prior.depends_on = {"compute"};
    return prior;
}

Thoth::StepResult synthesize(Thoth::WorkflowEngine& engine,
                             const Thoth::StepExecutionContext& context,
                             const std::vector<std::string>& dependsOn) {
    PlanStep step;
    step.step_id = "synthesis";
    step.type = StepType::LLM;
    step.description = "Answer using evidence and applicable computations.";
    step.depends_on = dependsOn;
    return engine.executeStep(step, "fixed-stage3-plan", context);
}

std::string promptOf(const Thoth::StepResult& result) {
    if (!result.success || !result.data.contains("data")) {
        return {};
    }
    return result.data["data"].value("synthesis_prompt", "");
}

}  // namespace

int main() {
    ::setenv("THOTH_MOCK_LLM", "true", 1);
    ::setenv("THOTH_SYNTHESIS_TRAJECTORY_INJECTION", "off", 1);

    const auto root =
        std::filesystem::temp_directory_path() / "thoth_synthesis_computation_tests";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    const WorkspaceEnvGuard workspaceGuard(root);

    Config config;
    config.allow_evaluate_tool_in_plans = true;
    config.synthesis_max_context_chars = 8192;
    auto registry = std::make_shared<ToolRegistry>();
    auto metrics = std::make_shared<Thoth::StepMetricsRepository>((root / "metrics.db").string());
    Thoth::WorkflowEngine engine(registry, nullptr, nullptr, metrics);
    engine.setConfig(&config);

    const auto operations = nlohmann::json::array({
        {{"op", "mul"}, {"args", {3, 30}}, {"id", "product"}},
        {{"op", "eq"}, {"args", {90, 90}}, {"id", "equality"}},
        {{"op", "ge"}, {"args", {90, 30}}, {"id", "bound"}},
    });
    PlanStep compute = evaluateStep("compute", operations);
    const auto computeResult = engine.executeStep(compute, "fixed-stage3-plan");
    expect(computeResult.success, "fixed plan: authorized evaluate succeeds");
    expect(computeResult.data.contains("goal_plan_authorization")
               && computeResult.data["goal_plan_authorization"].value("authorized", false)
               && computeResult.data["goal_plan_authorization"].value("policy", "")
                   == "evaluate_only",
           "authorized result carries durable evaluate-only dispatch provenance");

    Thoth::StepExecutionContext dependent;
    dependent.goal = "Check the supplied arithmetic and explain its limited scope.";
    dependent.prior_steps = {
        retrievalPrior(),
        toolPrior(compute, computeResult),
        bridgePrior(),
    };
    const auto delivered = synthesize(engine, dependent, {"bridge"});
    expect(delivered.success, "indirect dependency synthesis succeeds");
    const std::string prompt = promptOf(delivered);
    expect(prompt.find("[Verified computations — deterministic framework]") != std::string::npos,
           "prompt includes framework computation section");
    expect(prompt.find("\"source_step_id\":\"compute\"") != std::string::npos,
           "prompt preserves source step identity");
    expect(prompt.find("\"op\":\"mul\"") != std::string::npos
               && prompt.find("\"args\":[3,30]") != std::string::npos
               && prompt.find("\"result\":90.0") != std::string::npos,
           "prompt preserves operation, operands, and result");
    expect(prompt.find("\"verification_scope\":\"arithmetic_comparison_boolean_only\"")
               != std::string::npos,
           "prompt preserves verification scope");
    expect(prompt.find("do not independently verify operand provenance") != std::string::npos,
           "prompt states provenance/domain limitation");
    const auto evidencePos = prompt.find("[Retrieved Context]");
    const auto computePos = prompt.find("[Verified computations");
    const auto intermediatePos =
        prompt.find("[Prior Intermediate Conclusions — provisional / model-generated]");
    expect(evidencePos < computePos && computePos < intermediatePos,
           "prompt order: evidence, computation, existing intermediate conclusions");

    const auto& included = delivered.data["included_computations"];
    expect(delivered.data.value("computations_delivery", "") == "full",
           "provenance overall delivery full");
    expect(included.is_array() && included.size() == 1
               && included[0].value("source_step_id", "") == "compute"
               && included[0].value("delivery", "") == "full"
               && included[0].value("verification_scope", "")
                   == "arithmetic_comparison_boolean_only"
               && !included[0].value("content_sha256", "").empty(),
           "provenance records source, scope, hash, and full delivery");

    // No applicable computation: an unrelated successful evaluate record is excluded
    // and prompt bytes are identical to the no-computation baseline.
    Thoth::StepExecutionContext baseline;
    baseline.goal = dependent.goal;
    baseline.prior_steps = {retrievalPrior()};
    const auto baselineResult = synthesize(engine, baseline, {"retrieve"});

    Thoth::StepExecutionContext unrelated = baseline;
    unrelated.prior_steps.push_back(toolPrior(compute, computeResult));
    const auto unrelatedResult = synthesize(engine, unrelated, {"retrieve"});
    expect(promptOf(baselineResult) == promptOf(unrelatedResult),
           "unrelated evaluate preserves byte-identical prompt");
    expect(unrelatedResult.data.value("computations_delivery", "") == "none"
               && unrelatedResult.data["included_computations"].empty(),
           "unrelated evaluate excluded from provenance");

    // A non-evaluate tool cannot smuggle an evaluate-shaped result.
    Thoth::StepExecutionContext spoofed = baseline;
    auto spoof = toolPrior(compute, computeResult);
    spoof.step_id = "spoof";
    spoof.tool_name = "summarize_text";
    spoofed.prior_steps.push_back(spoof);
    const auto spoofedResult = synthesize(engine, spoofed, {"retrieve", "spoof"});
    expect(promptOf(spoofedResult).find("[Verified computations") == std::string::npos,
           "non-evaluate tool result excluded");

    // A direct-registry success did not pass goal-plan dispatch authorization.
    EvaluateTool directTool;
    const nlohmann::json directOutput =
        directTool.execute({{"operations", operations}});
    Thoth::StepResult directResult;
    directResult.success = true;
    directResult.data = directOutput;
    PlanStep directStep = evaluateStep("direct", operations);
    Thoth::StepExecutionContext directContext = baseline;
    directContext.prior_steps.push_back(toolPrior(directStep, directResult));
    const auto directSynthesis = synthesize(engine, directContext, {"retrieve", "direct"});
    expect(promptOf(directSynthesis).find("[Verified computations") == std::string::npos,
           "direct-registry evaluate without goal authorization excluded");

    // Unauthorized/failed evaluate result is excluded.
    config.allow_evaluate_tool_in_plans = false;
    PlanStep deniedStep = evaluateStep("denied", operations);
    const auto deniedResult = engine.executeStep(deniedStep, "fixed-stage3-denied");
    expect(!deniedResult.success, "unauthorized evaluate fails");
    Thoth::StepExecutionContext deniedContext = baseline;
    deniedContext.prior_steps.push_back(toolPrior(deniedStep, deniedResult));
    const auto deniedSynthesis = synthesize(engine, deniedContext, {"retrieve", "denied"});
    expect(promptOf(deniedSynthesis).find("[Verified computations") == std::string::npos,
           "failed/unauthorized evaluate excluded");
    config.allow_evaluate_tool_in_plans = true;

    // Whole-record budgeting: omit an oversized record; do not truncate it.
    nlohmann::json manyOps = nlohmann::json::array();
    for (int i = 0; i < 32; ++i) {
        manyOps.push_back({{"op", "add"}, {"args", {i, i + 1}}, {"id", "op-" + std::to_string(i)}});
    }
    PlanStep largeStep = evaluateStep("large-compute", manyOps);
    const auto largeResult = engine.executeStep(largeStep, "fixed-stage3-budget");
    expect(largeResult.success, "large bounded evaluate succeeds");
    Thoth::StepExecutionContext largeContext = baseline;
    largeContext.prior_steps.push_back(toolPrior(largeStep, largeResult));

    const std::size_t baselineChars = promptOf(baselineResult).size();
    config.synthesis_max_context_chars = static_cast<int>(baselineChars + 250);
    const auto omitted = synthesize(engine, largeContext, {"retrieve", "large-compute"});
    const auto baselineTight = synthesize(engine, baseline, {"retrieve"});
    expect(promptOf(omitted) == promptOf(baselineTight),
           "omitted computation does not alter prompt bytes");
    expect(omitted.data.value("computations_delivery", "") == "omitted"
               && omitted.data["included_computations"].size() == 1
               && omitted.data["included_computations"][0].value("delivery", "") == "omitted"
               && omitted.data["included_computations"][0].value("delivered_chars", -1) == 0,
           "budget omission recorded without partial computation");
    expect(promptOf(omitted).find("truncated") == std::string::npos,
           "computation record is never text-truncated");

    std::filesystem::remove_all(root);
    if (g_failures != 0) {
        std::cerr << g_failures << " failure(s)\n";
        return 1;
    }
    std::cout << "All synthesis computation tests passed\n";
    return 0;
}
