/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — experimental prompt capture regressions
 *
 * Licensed under the MIT License (see LICENSE in the project root)
 */
#include "alp_sha256.h"
#include "config.h"
#include "generation_call.h"
#include "json.hpp"
#include "llm_interface.h"
#include "robustness_mock_responses.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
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

struct EnvGuard {
    const char* prev_logs = nullptr;
    const char* prev_capture = nullptr;
    const char* prev_mock = nullptr;
    std::string root;
    explicit EnvGuard(const std::string& name) {
        prev_logs = std::getenv("THOTH_LOGS_PATH");
        prev_capture = std::getenv("THOTH_EXPERIMENTAL_PROMPT_CAPTURE");
        prev_mock = std::getenv("THOTH_MOCK_LLM");
        root = "/tmp/thoth-exp-prompt-cap-" + name;
        fs::remove_all(root);
        fs::create_directories(root + "/logs");
        setenv("THOTH_LOGS_PATH", (root + "/logs").c_str(), 1);
        setenv("THOTH_MOCK_LLM", "true", 1);
        unsetenv("THOTH_EXPERIMENTAL_PROMPT_CAPTURE");
        Thoth::RobustnessMockResponses::reset();
    }
    ~EnvGuard() {
        Thoth::RobustnessMockResponses::reset();
        restore("THOTH_LOGS_PATH", prev_logs);
        restore("THOTH_EXPERIMENTAL_PROMPT_CAPTURE", prev_capture);
        restore("THOTH_MOCK_LLM", prev_mock);
        fs::remove_all(root);
    }
    static void restore(const char* key, const char* value) {
        if (value) setenv(key, value, 1);
        else unsetenv(key);
    }
};

std::string capturePath(const EnvGuard& env) {
    return env.root + "/logs/experimental_prompts.jsonl";
}

std::vector<nlohmann::json> readLines(const std::string& path) {
    std::vector<nlohmann::json> out;
    std::ifstream in(path);
    if (!in) return out;
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        out.push_back(nlohmann::json::parse(line));
    }
    return out;
}

void testDefaultOffNoFile() {
    EnvGuard env("off");
    Config config;
    LLMInterface llm(LLMBackend::Ollama, &config);
    Thoth::RobustnessMockResponses::push("{\"plan\":[]}");
    Thoth::GenerationCallContext ctx;
    ctx.call_type = "plan";
    ctx.session_id = "s-off";
    ctx.plan_id = "p-off";
    const std::string prompt = "PLANNER_PROMPT_MARKER_OFF_UNIQUE";
    auto outcome = llm.generateCall(prompt, -1, {}, ctx);
    expect(outcome.ok, "off: mock generateCall ok");
    expect(!fs::exists(capturePath(env)), "off: no experimental_prompts.jsonl when unset");
}

void testCapturePlanSynthesisEval() {
    EnvGuard env("on");
    setenv("THOTH_EXPERIMENTAL_PROMPT_CAPTURE", "1", 1);
    Config config;
    LLMInterface llm(LLMBackend::Ollama, &config);

    const std::string planPrompt = "PLAN_PROMPT_BODY_AAA";
    const std::string synthPrompt = "SYNTH_PROMPT_BODY_BBB";
    const std::string evalPrompt = "STAGE2_EVAL_PROMPT_CCC";

    Thoth::RobustnessMockResponses::push("plan-ok");
    Thoth::RobustnessMockResponses::push("synth-ok");
    Thoth::RobustnessMockResponses::push("eval-ok");

    {
        Thoth::GenerationCallContext ctx;
        ctx.call_type = "plan";
        ctx.session_id = "s1";
        ctx.plan_id = "plan-1";
        ctx.task_id = "task-1";
        ctx.reflection = true;
        ctx.attempt = 0;
        auto o = llm.generateCall(planPrompt, -1, {}, ctx);
        expect(o.ok && !o.generation_id.empty(), "on: plan generateCall");
    }
    {
        Thoth::GenerationCallContext ctx;
        ctx.call_type = "synthesis";
        ctx.session_id = "s1";
        ctx.plan_id = "plan-1";
        auto o = llm.generateCall(synthPrompt, -1, {}, ctx);
        expect(o.ok, "on: synthesis generateCall");
    }
    {
        Thoth::GenerationCallContext ctx;
        ctx.call_type = "experience_eval";
        ctx.session_id = "s1";
        ctx.plan_id = "plan-1";
        auto o = llm.generateCall(evalPrompt, -1, {}, ctx);
        expect(o.ok, "on: experience_eval generateCall");
    }
    // Non-allowlisted type must not append.
    Thoth::RobustnessMockResponses::push("skip-me");
    {
        Thoth::GenerationCallContext ctx;
        ctx.call_type = "cm1_discovery";
        auto o = llm.generateCall("SHOULD_NOT_CAPTURE", -1, {}, ctx);
        expect(o.ok, "on: cm1_discovery still works");
    }

    auto lines = readLines(capturePath(env));
    expect(lines.size() == 3, "on: exactly 3 captured lines");
    if (lines.size() != 3) return;

    expect(lines[0]["call_type"] == "plan", "on: line0 plan");
    expect(lines[0]["prompt"] == planPrompt, "on: line0 prompt exact");
    expect(lines[0]["prompt_sha256"] == Thoth::sha256Hex(planPrompt),
           "on: line0 sha matches prompt");
    expect(lines[0]["plan_id"] == "plan-1", "on: line0 plan_id");
    expect(lines[0]["session_id"] == "s1", "on: line0 session_id");
    expect(lines[0]["task_id"] == "task-1", "on: line0 task_id");
    expect(lines[0]["reflection"] == true, "on: line0 reflection");
    expect(lines[0].contains("generation_id") && !lines[0]["generation_id"].get<std::string>().empty(),
           "on: line0 generation_id");
    expect(lines[0]["inference_mode"] == "completions" || lines[0]["inference_mode"] == "chat",
           "on: line0 inference_mode present");

    expect(lines[1]["call_type"] == "synthesis" && lines[1]["prompt"] == synthPrompt,
           "on: line1 synthesis prompt exact");
    expect(lines[1]["prompt_sha256"] == Thoth::sha256Hex(synthPrompt),
           "on: line1 sha");

    expect(lines[2]["call_type"] == "experience_eval" && lines[2]["prompt"] == evalPrompt,
           "on: line2 stage2 eval prompt exact");
    expect(lines[2]["prompt_sha256"] == Thoth::sha256Hex(evalPrompt),
           "on: line2 sha");
}

void testRevisionCaptured() {
    EnvGuard env("rev");
    setenv("THOTH_EXPERIMENTAL_PROMPT_CAPTURE", "1", 1);
    Config config;
    LLMInterface llm(LLMBackend::Ollama, &config);
    Thoth::RobustnessMockResponses::push("rev-ok");
    const std::string prompt = "REVISION_PROMPT_DDD";
    Thoth::GenerationCallContext ctx;
    ctx.call_type = "revision";
    ctx.plan_id = "p-rev";
    llm.generateCall(prompt, -1, {}, ctx);
    auto lines = readLines(capturePath(env));
    expect(lines.size() == 1 && lines[0]["prompt"] == prompt, "rev: revision captured");
}

}  // namespace

int main() {
    testDefaultOffNoFile();
    testCapturePlanSynthesisEval();
    testRevisionCaptured();
    if (g_failures > 0) {
        std::cerr << g_failures << " experimental prompt capture assertion(s) failed\n";
        return 1;
    }
    std::cout << "All experimental prompt capture regressions passed\n";
    return 0;
}
