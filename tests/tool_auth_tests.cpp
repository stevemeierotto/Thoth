/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — M0.3 deterministic tool authorization
 *
 * Licensed under the MIT License (see LICENSE in the project root)
 */

#include "command_processor.h"
#include "config.h"
#include "decision_trace.h"
#include "embedding_engine.h"
#include "fixed_evidence_containment.h"
#include "index_manager.h"
#include "llm_interface.h"
#include "memory.h"
#include "prompt_factory.h"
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

class ProbeTool : public ITool {
public:
    ProbeTool(std::string name, bool needs_confirmation, int* calls)
        : name_(std::move(name)), needs_confirmation_(needs_confirmation), calls_(calls) {}

    std::string name() const override { return name_; }
    std::string description() const override { return "m0.3 probe"; }
    nlohmann::json input_schema() const override {
        return {{"type", "object"}, {"additionalProperties", true}};
    }
    bool requires_confirmation() const override { return needs_confirmation_; }
    nlohmann::json execute(const nlohmann::json& input) const override {
        if (calls_) {
            ++*calls_;
        }
        return {{"status", "success"},
                {"data", {{"echo", input}}},
                {"error_message", nullptr}};
    }

private:
    std::string name_;
    bool needs_confirmation_;
    int* calls_;
};

nlohmann::json parseOrEmpty(const std::string& text) {
    try {
        return nlohmann::json::parse(text);
    } catch (...) {
        return nlohmann::json::object();
    }
}

std::string pendingIdOf(const nlohmann::json& body) {
    if (body.contains("data") && body["data"].is_object()) {
        return body["data"].value("pending_id", "");
    }
    return "";
}

struct ChatHarness {
    std::filesystem::path dir;
    Config config;
    std::unique_ptr<Memory> memory;
    std::unique_ptr<EmbeddingEngine> engine;
    std::unique_ptr<IndexManager> index;
    std::unique_ptr<RAGPipeline> rag;
    std::unique_ptr<LLMInterface> llm;
    std::unique_ptr<CommandProcessor> processor;

    explicit ChatHarness(const std::string& label) {
        dir = std::filesystem::temp_directory_path() / "thoth_m03_tool_auth" / label;
        std::filesystem::create_directories(dir);
        config.database_path = (dir / "memory.db").string();
        config.enable_tools = true;
        config.allow_shell_exec = false;
        memory = std::make_unique<Memory>(config);
        engine = std::make_unique<EmbeddingEngine>(EmbeddingEngine::Method::TfIdf, &config);
        index = std::make_unique<IndexManager>(engine.get());
        rag = std::make_unique<RAGPipeline>(std::move(engine), index.get(), &config, memory.get());
        llm = std::make_unique<LLMInterface>(LLMBackend::Ollama, &config);
        processor = std::make_unique<CommandProcessor>(*memory, *rag, *llm, &config);
        processor->set_session_id("session-a");
    }

    ~ChatHarness() {
        processor.reset();
        llm.reset();
        rag.reset();
        index.reset();
        engine.reset();
        memory.reset();
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }
};

}  // namespace

int main() {
    {
        ChatHarness prompt("prompt");
        PromptFactory factory(*prompt.memory, *prompt.rag);
        PromptFactory::PromptConfig pcfg;
        pcfg.enableTools = true;
        factory.setConfig(pcfg);
        const std::string prompt_text = factory.buildConversationPrompt("run tests");
        expect(prompt_text.find("MUST include \"confirmed\": true") == std::string::npos,
               "prompt does not instruct model self-confirmation");
        expect(prompt_text.find("operator confirmation") != std::string::npos,
               "prompt states operator confirmation");
    }

    {
        int confirm_calls = 0;
        int open_calls = 0;
        Config registry_cfg;
        ToolRegistry::instance().setConfig(&registry_cfg);
        ToolRegistry::instance().registerTool(
            std::make_unique<ProbeTool>("run_tests", true, &confirm_calls));
        ToolRegistry::instance().registerTool(
            std::make_unique<ProbeTool>("summarize_text", false, &open_calls));

        const auto model_confirmed = ToolRegistry::instance().executeTool(
            "run_tests", {{"confirmed", true}, {"filter", "Auth"}});
        expect(model_confirmed.value("status", "") == "error",
               "registry ignores model confirmed:true");
        expect(confirm_calls == 0, "registry confirmed:true does not execute");

        const auto granted = ToolRegistry::instance().executeTool(
            "run_tests", {{"filter", "Auth"}}, ToolExecutionGrant::Operator);
        expect(granted.value("status", "") == "success",
               "registry operator grant executes confirmation tool");
        expect(confirm_calls == 1, "registry operator grant executes once");
    }

    {
        ChatHarness chat("chat");
        ToolRegistry::instance().setConfig(&chat.config);
        int confirm_calls = 0;
        int open_calls = 0;
        ToolRegistry::instance().registerTool(
            std::make_unique<ProbeTool>("run_tests", true, &confirm_calls));
        ToolRegistry::instance().registerTool(
            std::make_unique<ProbeTool>("summarize_text", false, &open_calls));
        DecisionTrace trace;

        const nlohmann::json confirmed_call = {
            {"tool_call",
             {{"name", "run_tests"},
              {"input", {{"confirmed", true}, {"filter", "Auth"}}}}}};
        const auto pending_body =
            parseOrEmpty(chat.processor->processToolCall(confirmed_call.dump(), trace));
        expect(pending_body.value("status", "") == "error",
               "chat confirmed:true stays pending");
        expect(pending_body.contains("data")
                   && pending_body["data"].value("requires_confirmation", false),
               "chat confirmed:true requires operator confirmation");
        expect(confirm_calls == 0, "chat confirmed:true does not execute");
        const std::string pending_id = pendingIdOf(pending_body);
        expect(!pending_id.empty(), "chat pending id issued");

        const auto replay_before =
            parseOrEmpty(chat.processor->approvePendingToolCall("pending-missing"));
        expect(replay_before.value("status", "") == "error",
               "altered pending id is rejected");
        expect(confirm_calls == 0, "altered pending id does not execute");

        const auto approved =
            parseOrEmpty(chat.processor->approvePendingToolCall(pending_id));
        expect(approved.value("status", "") == "success",
               "operator approval executes exact pending operation");
        expect(confirm_calls == 1, "operator approval executes once");
        expect(approved.contains("data") && approved["data"].contains("echo")
                   && approved["data"]["echo"].value("filter", "") == "Auth",
               "approved execution uses stored pending input");
        expect(!approved["data"]["echo"].contains("confirmed"),
               "approved execution strips model confirmed field");

        const auto replay =
            parseOrEmpty(chat.processor->approvePendingToolCall(pending_id));
        expect(replay.value("status", "") == "error", "replayed approval is rejected");
        expect(confirm_calls == 1, "replayed approval does not execute again");

        const auto pending_deny_body =
            parseOrEmpty(chat.processor->processToolCall(confirmed_call.dump(), trace));
        const std::string deny_id = pendingIdOf(pending_deny_body);
        const auto denied = parseOrEmpty(chat.processor->denyPendingToolCall(deny_id));
        expect(denied.value("error_message", "").find("denied by operator")
                   != std::string::npos,
               "operator denial message");
        expect(confirm_calls == 1, "operator denial does not execute");
        const auto deny_replay =
            parseOrEmpty(chat.processor->approvePendingToolCall(deny_id));
        expect(deny_replay.value("status", "") == "error",
               "approval after denial is rejected");

        const auto pending_reset_body =
            parseOrEmpty(chat.processor->processToolCall(confirmed_call.dump(), trace));
        const std::string reset_id = pendingIdOf(pending_reset_body);
        chat.processor->set_session_id("session-b");
        const auto reset_approve =
            parseOrEmpty(chat.processor->approvePendingToolCall(reset_id));
        expect(reset_approve.value("status", "") == "error",
               "session reset invalidates pending approval");
        expect(confirm_calls == 1, "session reset does not execute");
        chat.processor->set_session_id("session-a");

        const auto pending_cancel_body =
            parseOrEmpty(chat.processor->processToolCall(confirmed_call.dump(), trace));
        const std::string cancel_id = pendingIdOf(pending_cancel_body);
        chat.processor->cancelPendingToolAuthorization();
        const auto cancel_approve =
            parseOrEmpty(chat.processor->approvePendingToolCall(cancel_id));
        expect(cancel_approve.value("status", "") == "error",
               "cancellation invalidates pending approval");
        expect(confirm_calls == 1, "cancellation does not execute");

        const nlohmann::json altered_call = {
            {"tool_call",
             {{"name", "run_tests"},
              {"input", {{"confirmed", true}, {"filter", "Other"}}}}}};
        const auto first_pending =
            parseOrEmpty(chat.processor->processToolCall(confirmed_call.dump(), trace));
        const std::string first_id = pendingIdOf(first_pending);
        const auto second_pending =
            parseOrEmpty(chat.processor->processToolCall(altered_call.dump(), trace));
        const std::string second_id = pendingIdOf(second_pending);
        expect(first_id != second_id, "altered request issues a new pending id");
        const auto stale_approve =
            parseOrEmpty(chat.processor->approvePendingToolCall(first_id));
        expect(stale_approve.value("status", "") == "error",
               "approval of replaced pending operation is rejected");
        expect(confirm_calls == 1, "altered request does not execute original");
        const auto second_approve =
            parseOrEmpty(chat.processor->approvePendingToolCall(second_id));
        expect(second_approve.value("status", "") == "success",
               "new pending operation can be approved");
        expect(second_approve["data"]["echo"].value("filter", "") == "Other",
               "approved altered pending uses the new stored input");
        expect(confirm_calls == 2, "altered pending approval executes once");

        const nlohmann::json sum_call = {
            {"tool_call",
             {{"name", "summarize_text"}, {"input", {{"text", "hello"}, {"num_sentences", 1}}}}}};
        const auto sum_body =
            parseOrEmpty(chat.processor->processToolCall(sum_call.dump(), trace));
        expect(sum_body.value("status", "") == "success",
               "non-confirmation chat tool still executes");
        expect(open_calls == 1, "non-confirmation chat tool executes once");

        chat.config.enable_tools = false;
        const auto disabled_sum =
            parseOrEmpty(chat.processor->processToolCall(sum_call.dump(), trace));
        expect(disabled_sum.value("error_message", "") == "Chat tools are disabled",
               "enable_tools false denies chat execution");
        expect(open_calls == 1, "enable_tools false does not execute tools");
        const auto disabled_confirm =
            parseOrEmpty(chat.processor->processToolCall(confirmed_call.dump(), trace));
        expect(disabled_confirm.value("error_message", "") == "Chat tools are disabled",
               "enable_tools false denies confirmation-required chat tools");
        expect(confirm_calls == 2, "enable_tools false does not execute confirmation tool");
        chat.config.enable_tools = true;

        const nlohmann::json eval_call = {
            {"tool_call",
             {{"name", "evaluate"},
              {"input",
               {{"operations",
                 nlohmann::json::array({{{"op", "add"}, {"args", {1, 1}}}})}}}}}};
        const auto eval_body =
            parseOrEmpty(chat.processor->processToolCall(eval_call.dump(), trace));
        expect(eval_body.value("error_message", "").find("not available for chat")
                   != std::string::npos,
               "chat evaluate remains blocked");
    }

    {
        const auto dir =
            std::filesystem::temp_directory_path() / "thoth_m03_tool_auth_workflow";
        std::filesystem::create_directories(dir);
        Config cfg;
        cfg.allow_evaluate_tool_in_plans = false;
        cfg.allow_shell_exec = false;
        auto metrics = std::make_shared<Thoth::StepMetricsRepository>(
            (dir / "metrics.db").string());
        auto registry = std::make_shared<ToolRegistry>();
        registry->setConfig(&cfg);
        int confirm_calls = 0;
        registry->registerTool(std::make_unique<ProbeTool>("run_tests", true, &confirm_calls));
        Thoth::WorkflowEngine engine(registry, nullptr, nullptr, metrics);
        engine.setConfig(&cfg);

        PlanStep run;
        run.step_id = "t-run";
        run.type = StepType::TOOL;
        run.payload = {{"tool", "run_tests"},
                       {"args", {{"confirmed", true}, {"filter", "Auth"}}}};
        const auto denied = engine.executeStep(run, "plan-confirm");
        expect(!denied.success, "workflow does not auto-confirm confirmation tools");
        expect(confirm_calls == 0, "workflow auto-confirm path does not execute");

        PlanStep eval;
        eval.step_id = "t-eval";
        eval.type = StepType::TOOL;
        eval.payload = {{"tool", "evaluate"},
                        {"args",
                         {{"operations",
                           nlohmann::json::array({{{"op", "mul"}, {"args", {3, 30}}}})}}}};
        const auto eval_off = engine.executeStep(eval, "plan-eval-off");
        expect(!eval_off.success, "evaluate remains unauthorized when flag is off");

        cfg.allow_evaluate_tool_in_plans = true;
        const auto run_on = engine.executeStep(run, "plan-eval-only");
        expect(!run_on.success, "evaluate-only policy denies confirmation tools");
        expect(run_on.error_message.find("Only the evaluate tool") != std::string::npos,
               "operator path cannot override evaluate-only");
        expect(confirm_calls == 0, "evaluate-only denial does not execute");

        const auto eval_on = engine.executeStep(eval, "plan-eval-on");
        expect(eval_on.success, "evaluate-only policy still allows evaluate");

        PlanStep resumed = run;
        const auto resumed_denied = engine.executeStep(resumed, "plan-resume");
        expect(!resumed_denied.success, "resume/hand-built confirmation tool stays denied");
        expect(confirm_calls == 0, "resume path does not auto-confirm");

        std::filesystem::remove_all(dir);
    }

    {
        int confirm_calls = 0;
        ToolRegistry registry;
        registry.registerTool(std::make_unique<ProbeTool>("run_tests", true, &confirm_calls));
        Thoth::FixedEvidenceContainment::enable();
        const auto contained = registry.executeTool(
            "run_tests", {{"confirmed", true}}, ToolExecutionGrant::Operator);
        expect(contained.value("error_message", "") == "fixed_evidence_containment",
               "containment still wins over operator grant");
        expect(confirm_calls == 0, "containment prevents execution after grant");
    }

    if (g_failures > 0) {
        std::cerr << g_failures << " failure(s)\n";
        return 1;
    }
    std::cout << "all tool authorization tests passed\n";
    return 0;
}
