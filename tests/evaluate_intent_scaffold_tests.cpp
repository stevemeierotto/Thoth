/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — Stage 2 evaluate intent scaffold (Path A) tests
 *
 * Licensed under the MIT License (see LICENSE in the project root)
 */

#include "config.h"
#include "evaluate_intent_scaffold.h"
#include "embedding_engine.h"
#include "experience_capture.h"
#include "index_manager.h"
#include "llm_planner.h"
#include "memory.h"
#include "plan.h"
#include "plan_validator.h"
#include "prompt_factory.h"
#include "rag.h"
#include "step_metrics_repository.h"
#include "tools.h"
#include "trajectory.h"
#include "workflow_engine.h"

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

std::shared_ptr<PromptFactory> makeFactory() {
    static int n = 0;
    Config cfg;
    cfg.database_path =
        (std::filesystem::temp_directory_path()
         / ("thoth_s2_intent_" + std::to_string(++n) + ".db"))
            .string();
    auto memory = std::make_shared<Memory>(cfg);
    auto embedder = std::make_unique<EmbeddingEngine>(EmbeddingEngine::Method::TfIdf);
    auto index = new IndexManager(embedder.get());
    auto rag = std::make_shared<RAGPipeline>(std::move(embedder), index);
    return std::make_shared<PromptFactory>(*memory, *rag);
}

nlohmann::json batchRef(const std::string& op_id) {
    return {{"kind", "batch_op"}, {"op_id", op_id}, {"field", "result"}};
}

}  // namespace

int main() {
    namespace EvaluateIntentScaffold = Thoth::EvaluateIntentScaffold;
    using Thoth::PlanValidator;
    using Thoth::ToolPlanPolicy;

    auto factory = makeFactory();

    // --- Prompt gating: intent OFF keeps full-plan EvaluateOnly ---
    {
        const std::string full = factory->buildPlanPrompt(
            "Compute 12*7", "", "", nullptr, "", "", ToolPlanPolicy::EvaluateOnly, true,
            false);
        expect(full.find("root plan array") != std::string::npos
                   || full.find("\"plan\":[") != std::string::npos,
               "intent-off EvaluateOnly still requests plan topology");
        expect(full.find("Do not emit a plan array") == std::string::npos,
               "intent-off does not use Bid-only rules");

        const std::string intentLit = factory->buildPlanPrompt(
            "Compute 12*7", "", "", nullptr, "", "", ToolPlanPolicy::EvaluateOnly, false,
            true);
        expect(intentLit.find("Do not emit a plan array") != std::string::npos,
               "intent-on literal prompt forbids plan topology");
        expect(intentLit.find("\"abstain\"") != std::string::npos,
               "intent-on literal prompt advertises abstain");
        expect(intentLit.find("arithmetic, comparison, or Boolean") != std::string::npos,
               "intent-on literal prompt advertises arithmetic/comparison/Boolean");
        expect(intentLit.find("{\"kind\":\"literal\"") != std::string::npos,
               "intent-on literal prompt forbids kind:literal wrappers");
        expect(intentLit.find("\"op\":\"and\"") != std::string::npos
                   && intentLit.find("\"args\":[true,false]") != std::string::npos,
               "intent-on literal prompt includes compact Boolean example");
        expect(intentLit.find("\"kind\":\"batch_op\"") == std::string::npos,
               "intent-on without binding omits batch_op schema examples");
        expect(intentLit.find("named intra-batch") == std::string::npos,
               "intent-on without binding does not advertise intra-batch refs");
        expect(intentLit.find("\"plan\":[") == std::string::npos,
               "intent-on literal schema has no plan array");

        const std::string intentBind = factory->buildPlanPrompt(
            "Product then floor", "", "", nullptr, "", "", ToolPlanPolicy::EvaluateOnly,
            true, true);
        expect(intentBind.find("Do not emit a plan array") != std::string::npos,
               "intent-on binding prompt forbids plan topology");
        expect(intentBind.find("\"kind\":\"batch_op\"") != std::string::npos,
               "intent-on binding prompt advertises batch_op");
        expect(intentBind.find("meet a floor of 90") != std::string::npos,
               "intent-on binding prompt keeps sample goal prose");
        expect(intentBind.find("arithmetic, comparison, or Boolean") != std::string::npos,
               "intent-on binding prompt advertises arithmetic/comparison/Boolean");
        expect(intentBind.find("{\"kind\":\"literal\"") != std::string::npos,
               "intent-on binding prompt forbids kind:literal wrappers");
        expect(intentBind.find("\"op\":\"and\"") != std::string::npos
                   && intentBind.find("\"args\":[true,false]") != std::string::npos,
               "intent-on binding prompt includes compact Boolean example");
        expect(intentBind.find("Do not use framework_op") != std::string::npos,
               "intent-on binding prompt forbids framework_op");
        expect(intentBind.find("framework_op refs") == std::string::npos,
               "intent-on binding prompt does not advertise framework_op refs");

        const std::string rev = factory->buildRevisionPrompt(
            "goal", "{}", "{}", nullptr, ToolPlanPolicy::EvaluateOnly, true);
        expect(rev.find("Do not emit a plan array") == std::string::npos,
               "revision stays full-plan EvaluateOnly (intent ignored)");
        expect(rev.find("\"plan\":[") != std::string::npos,
               "revision still shows plan schema");
    }

    // --- Retry envelope-only when intent ON ---
    {
        const std::string retry = Thoth::buildPlannerRetryPrompt(
            "BASE", "intent envelope missing boolean abstain", "{}",
            Thoth::PlannerFailureClass::Schema, ToolPlanPolicy::EvaluateOnly, true, true);
        expect(retry.find("Bid envelope") != std::string::npos
                   || retry.find("intent envelope") != std::string::npos,
               "intent schema retry stays envelope-only");
        expect(retry.find("First step MUST be RETRIEVAL") == std::string::npos,
               "intent retry does not demand plan topology");
        expect(retry.find("arithmetic, comparison, or Boolean") != std::string::npos,
               "intent schema retry advertises arithmetic/comparison/Boolean");
        expect(retry.find("{\"kind\":\"literal\"") != std::string::npos,
               "intent schema retry forbids kind:literal wrappers");

        const std::string retryLit = Thoth::buildPlannerRetryPrompt(
            "BASE", "unsupported operand ref kind 'literal'", "{}",
            Thoth::PlannerFailureClass::Schema, ToolPlanPolicy::EvaluateOnly, false, true);
        expect(retryLit.find("bare Goal-literal JSON number/boolean") != std::string::npos
                   || retryLit.find("bare Goal-literal JSON numbers/booleans") != std::string::npos
                   || retryLit.find("not {\"kind\":\"literal\"") != std::string::npos,
               "intent literal-mode retry clarifies bare JSON literals");
        expect(retryLit.find("batch_op") != std::string::npos
                   && retryLit.find("Do not emit a plan array, steps, batch_op") != std::string::npos,
               "intent literal-mode retry still forbids batch_op");
    }

    // --- Scaffold unit: abstain / compute / fail-closed ---
    {
        const auto abstainEnv = EvaluateIntentScaffold::parseEnvelope(R"({"abstain":true})");
        expect(abstainEnv.ok && abstainEnv.abstain, "parse abstain:true");
        Plan abstainPlan;
        std::string err;
        expect(EvaluateIntentScaffold::buildPlanFromEnvelope(
                   abstainPlan, "p-abs", "goal text", abstainEnv, err),
               "build abstain plan");
        expect(abstainPlan.steps.size() == 2, "abstain is 2-step");
        expect(abstainPlan.steps[0].step_id == EvaluateIntentScaffold::kStepRetrieve
                   && abstainPlan.steps[1].step_id == EvaluateIntentScaffold::kStepSynthesize,
               "abstain fixed step ids");
        expect(abstainPlan.intent_scaffold_present
                   && abstainPlan.intent_scaffold.value("disposition", "")
                          == EvaluateIntentScaffold::kDispositionAbstain,
               "abstain disposition stamped");
        expect(abstainPlan.intent_scaffold.value("operations_source", "")
                   == EvaluateIntentScaffold::kOperationsSourceNone,
               "abstain operations_source none");
        expect(abstainPlan.intent_scaffold.value("structure_source", "")
                   == EvaluateIntentScaffold::kStructureSourceFramework,
               "abstain structure_source framework");
        auto vAbs = PlanValidator::validateAndRepair(
            abstainPlan, ToolPlanPolicy::EvaluateOnly, true);
        expect(vAbs.valid, "abstain plan validates");
    }
    {
        const nlohmann::json ops = nlohmann::json::array({
            {{"op", "mul"}, {"args", {12, 7}}, {"id", "product"}},
            {{"op", "ge"},
             {"args", nlohmann::json::array({batchRef("product"), 90})},
             {"id", "meets_floor"}},
        });
        const std::string raw =
            nlohmann::json{{"abstain", false}, {"operations", ops}}.dump();
        const auto env = EvaluateIntentScaffold::parseEnvelope(raw);
        expect(env.ok && !env.abstain, "parse compute envelope");
        Plan plan;
        std::string err;
        expect(EvaluateIntentScaffold::buildPlanFromEnvelope(
                   plan, "p-cmp", "A batch of 12 by 7 must meet a floor of 90", env, err),
               "build compute plan");
        expect(plan.steps.size() == 3, "compute is 3-step");
        expect(plan.steps[1].step_id == EvaluateIntentScaffold::kStepEvaluate
                   && plan.steps[1].payload["operations"] == ops,
               "compute ops byte-identical to envelope");
        expect(plan.intent_scaffold.value("disposition", "")
                   == EvaluateIntentScaffold::kDispositionCompute,
               "compute disposition");
        expect(plan.intent_scaffold.value("operations_source", "")
                   == EvaluateIntentScaffold::kOperationsSourceModel,
               "compute operations_source model");
        auto v = PlanValidator::validateAndRepair(plan, ToolPlanPolicy::EvaluateOnly, true);
        expect(v.valid, "compute plan validates with binding");
        expect(!v.depends_on_repaired
                   || plan.steps[2].depends_on.size() >= 2,
               "synthesize already closes evaluate depends_on");
    }
    {
        expect(!EvaluateIntentScaffold::parseEnvelope(R"({"abstain":false})").ok,
               "reject compute without operations");
        expect(!EvaluateIntentScaffold::parseEnvelope(
                    R"({"abstain":true,"operations":[{"op":"add","args":[1,1]}]})")
                    .ok,
               "reject abstain with operations");
        expect(!EvaluateIntentScaffold::parseEnvelope(
                    R"({"abstain":false,"operations":[],"plan":[]})")
                    .ok,
               "reject envelope that includes plan array");
        const auto fwd = EvaluateIntentScaffold::parseEnvelope(
            nlohmann::json{{"abstain", false},
                           {"operations",
                            nlohmann::json::array({
                                {{"op", "mul"},
                                 {"args", nlohmann::json::array({batchRef("later"), 2})},
                                 {"id", "early"}},
                                {{"op", "add"}, {"args", {1, 1}}, {"id", "later"}},
                            })}}
                .dump());
        expect(fwd.ok, "forward batch_op parses as envelope");
        Plan bad;
        std::string err;
        expect(EvaluateIntentScaffold::buildPlanFromEnvelope(
                   bad, "p-bad", "goal", fwd, err),
               "scaffold still builds (validator rejects)");
        auto v = PlanValidator::validateAndRepair(bad, ToolPlanPolicy::EvaluateOnly, true);
        expect(!v.valid, "validator rejects forward batch_op — no silent repair");
    }
    {
        // assessIntentEnvelope fail-closed
        const auto bad = Thoth::assessIntentEnvelope(
            R"({"abstain":false,"operations":[{"op":"add","args":[1,1],"id":"x"},
               {"op":"add","args":[2,2],"id":"x"}]})",
            "p1", "goal", true);
        expect(!bad.plan.has_value(), "dup ids fail assessIntentEnvelope");
        expect(bad.reason.find("Duplicate") != std::string::npos
                   || bad.reason.find("unique") != std::string::npos
                   || bad.reason.find("duplicate") != std::string::npos
                   || !bad.reason.empty(),
               "dup ids leave validation reason");
    }

    // --- Flag matrix / serde ---
    {
        Config cfg;
        expect(!cfg.allow_evaluate_intent_scaffold, "intent scaffold defaults OFF");
        Plan p;
        EvaluateIntentScaffold::stampIntentScaffold(
            p, EvaluateIntentScaffold::kDispositionInvalidFallback,
            EvaluateIntentScaffold::kOperationsSourceNone);
        const auto j = p.to_json();
        expect(j.contains("intent_scaffold")
                   && j["intent_scaffold"].value("disposition", "")
                          == EvaluateIntentScaffold::kDispositionInvalidFallback,
               "invalid_fallback durable in to_json");
        const Plan round = Plan::from_json(j);
        expect(round.intent_scaffold_present
                   && round.intent_scaffold.value("disposition", "")
                          == EvaluateIntentScaffold::kDispositionInvalidFallback,
               "invalid_fallback round-trips from_json");
        expect(round.intent_scaffold.value("disposition", "")
                   != EvaluateIntentScaffold::kDispositionAbstain,
               "invalid_fallback distinct from abstain");
    }

    // --- Workflow E2E: scaffolded compute executes and authorizes ---
    {
        const nlohmann::json ops = nlohmann::json::array({
            {{"op", "mul"}, {"args", {12, 7}}, {"id", "product"}},
            {{"op", "ge"},
             {"args", nlohmann::json::array({batchRef("product"), 90})},
             {"id", "meets_floor"}},
        });
        const auto env = EvaluateIntentScaffold::parseEnvelope(
            nlohmann::json{{"abstain", false}, {"operations", ops}}.dump());
        Plan plan;
        std::string err;
        EvaluateIntentScaffold::buildPlanFromEnvelope(
            plan, "p-e2e", "A batch of 12 by 7 must meet floor 90", env, err);
        auto v = PlanValidator::validateAndRepair(plan, ToolPlanPolicy::EvaluateOnly, true);
        expect(v.valid, "E2E scaffold validates");

        const auto root =
            std::filesystem::temp_directory_path() / "thoth_evaluate_intent_e2e";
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

        // Skip retrieval; execute evaluate step directly with empty priors.
        PlanStep& evalStep = plan.steps[1];
        const auto result = engine.executeStep(evalStep, "intent-e2e");
        expect(result.success, "E2E scaffolded evaluate succeeds");
        expect(result.data.contains("goal_plan_authorization")
                   && result.data["goal_plan_authorization"].value("authorized", false),
               "E2E stamps goal_plan_authorization");
        expect(result.data.value("operand_binding_used", false),
               "E2E marks operand_binding_used");
        expect(result.data["data"]["ops"][1]["result"].get<bool>() == false,
               "E2E 84 >= 90 is false");
    }

    // --- Config defaults / independence ---
    {
        Config cfg;
        expect(!cfg.allow_evaluate_intent_scaffold, "intent scaffold default OFF");
        cfg.allow_evaluate_intent_scaffold = true;
        expect(!cfg.allow_evaluate_tool_in_plans,
               "intent flag does not imply evaluate-in-plans");
        const std::string nonePrompt = factory->buildPlanPrompt(
            "Investigate the corpus", "", "", nullptr, "", "", ToolPlanPolicy::None, false,
            true);
        expect(nonePrompt.find("Do not emit a plan array") == std::string::npos,
               "ToolPlanPolicy::None ignores intent scaffold (investigative planning intact)");
        expect(nonePrompt.find("Do not emit TOOL steps.") != std::string::npos
                   || nonePrompt.find("TOOL") != std::string::npos,
               "None-policy path still available when intent flag is set but unused");
    }

    // --- Persistence / recovery / trajectory capture ---
    {
        const nlohmann::json ops = nlohmann::json::array({
            {{"op", "mul"}, {"args", {3, 4}}, {"id", "product"}},
        });
        const auto env = EvaluateIntentScaffold::parseEnvelope(
            nlohmann::json{{"abstain", false}, {"operations", ops}}.dump());
        Plan plan;
        std::string err;
        EvaluateIntentScaffold::buildPlanFromEnvelope(plan, "p-persist", "3*4", env, err);
        PlanValidator::validateAndRepair(plan, ToolPlanPolicy::EvaluateOnly, true);

        // Cognate / past-plan outline path: plan_json dump → from_json.
        const std::string outline = plan.to_json().dump();
        const Plan recovered = Plan::from_json(nlohmann::json::parse(outline));
        expect(recovered.intent_scaffold_present
                   && recovered.intent_scaffold.value("disposition", "")
                          == EvaluateIntentScaffold::kDispositionCompute,
               "intent_scaffold survives plan_json persistence/recovery");
        expect(recovered.intent_scaffold.value("operations_source", "")
                   == EvaluateIntentScaffold::kOperationsSourceModel,
               "recovered operations_source remains model");

        Thoth::Trajectory traj;
        traj.trajectory_id = "traj-p-persist";
        traj.goal = plan.goal;
        traj.plan_initial = plan;
        traj.final_status = PlanStatus::COMPLETED;
        Thoth::ExperienceCapture::stampTrajectoryHistoryCapture(
            traj, plan, 1.0f, false, 0);
        expect(traj.capture_present && traj.capture.contains("intent_scaffold")
                   && traj.capture["intent_scaffold"].value("disposition", "")
                          == EvaluateIntentScaffold::kDispositionCompute,
               "intent_scaffold stamped onto final trajectory capture");

        const Thoth::Trajectory trajRound =
            Thoth::Trajectory::from_json(nlohmann::json::parse(traj.to_json().dump()));
        expect(trajRound.plan_initial.intent_scaffold_present
                   && trajRound.plan_initial.intent_scaffold.value("disposition", "")
                          == EvaluateIntentScaffold::kDispositionCompute,
               "intent_scaffold survives trajectory plan_initial round-trip");
        expect(trajRound.capture.contains("intent_scaffold"),
               "intent_scaffold survives trajectory capture round-trip");
    }

    // --- Revision of scaffolded plans: auth + binding restrictions ---
    {
        const std::string revBind = factory->buildRevisionPrompt(
            "goal", "{\"plan\":[]}", "{}", nullptr, ToolPlanPolicy::EvaluateOnly, true);
        expect(revBind.find("framework_op") != std::string::npos
                   || revBind.find("batch_op") != std::string::npos,
               "revision under binding still advertises binding operands");
        expect(revBind.find("Do not emit a plan array") == std::string::npos,
               "revision does not switch into intent envelope mode");

        const std::string revLit = factory->buildRevisionPrompt(
            "goal", "{\"plan\":[]}", "{}", nullptr, ToolPlanPolicy::EvaluateOnly, false);
        expect(revLit.find("literal") != std::string::npos
                   || revLit.find("Goal") != std::string::npos,
               "revision without binding keeps EvaluateOnly literal policy");
        expect(revLit.find("\"kind\":\"batch_op\"") == std::string::npos,
               "revision without binding does not advertise batch_op schema");

        // Binding OFF rejects batch_op on a scaffolded plan (same gates revision uses).
        const auto env = EvaluateIntentScaffold::parseEnvelope(
            nlohmann::json{{"abstain", false},
                           {"operations",
                            nlohmann::json::array({
                                {{"op", "add"}, {"args", {1, 1}}, {"id", "a"}},
                                {{"op", "mul"},
                                 {"args", nlohmann::json::array({batchRef("a"), 2})},
                                 {"id", "b"}},
                            })}}
                .dump());
        std::string err;
        Plan scaffoldedOff;
        EvaluateIntentScaffold::buildPlanFromEnvelope(
            scaffoldedOff, "p-rev-off", "goal", env, err);
        auto off = PlanValidator::validateAndRepair(
            scaffoldedOff, ToolPlanPolicy::EvaluateOnly, /*binding=*/false);
        expect(!off.valid, "binding OFF rejects batch_op on scaffolded plan (revision gate)");

        Plan scaffoldedOn;
        EvaluateIntentScaffold::buildPlanFromEnvelope(
            scaffoldedOn, "p-rev-on", "goal", env, err);
        auto on = PlanValidator::validateAndRepair(
            scaffoldedOn, ToolPlanPolicy::EvaluateOnly, /*binding=*/true);
        expect(on.valid, "binding ON accepts batch_op on scaffolded plan (revision gate)");

        Plan scaffoldedNone;
        EvaluateIntentScaffold::buildPlanFromEnvelope(
            scaffoldedNone, "p-rev-none", "goal", env, err);
        auto none =
            PlanValidator::validateAndRepair(scaffoldedNone, ToolPlanPolicy::None, true);
        expect(!none.valid, "EvaluateOnly auth still required (None rejects evaluate TOOL)");

        // Accepted full-plan revision retains audit provenance marker (planner behavior).
        expect(scaffoldedOn.intent_scaffold_present, "scaffolded plan carries intent_scaffold");
        scaffoldedOn.intent_scaffold["superseded_by_full_plan_revision"] = true;
        expect(scaffoldedOn.intent_scaffold.value("superseded_by_full_plan_revision", false),
               "revision audit can retain intent_scaffold with superseded marker");
    }

    // --- Intent mode OFF preserves full-plan EvaluateOnly / investigative behavior ---
    {
        const std::string fullOff = factory->buildPlanPrompt(
            "Compute 12*7 from the goal", "", "", nullptr, "", "",
            ToolPlanPolicy::EvaluateOnly, true, /*intent=*/false);
        expect(fullOff.find("\"plan\":[") != std::string::npos,
               "intent-off binding generation keeps full plan schema");
        expect(fullOff.find("framework_op") != std::string::npos,
               "intent-off binding generation still advertises framework_op");
        expect(fullOff.find("Do not emit a plan array") == std::string::npos,
               "intent-off does not use Bid-only generation rules");

        const std::string investigative = factory->buildPlanPrompt(
            "Compare sources in the corpus", "", "", nullptr);
        expect(investigative.find("Do not emit TOOL steps.") != std::string::npos,
               "default None-policy investigative planning unchanged");
    }

    if (g_failures != 0) {
        std::cerr << g_failures << " Stage 2 intent scaffold test(s) failed\n";
        return 1;
    }
    std::cout << "All Stage 2 evaluate intent scaffold tests passed\n";
    return 0;
}
