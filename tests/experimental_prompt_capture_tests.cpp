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

void testDefaultOffAssessmentNoFile() {
    EnvGuard env("assess-off");
    Config config;
    LLMInterface llm(LLMBackend::Ollama, &config);
    Thoth::RobustnessMockResponses::push("{\"goal_accomplished\":\"yes\"}");
    Thoth::GenerationCallContext ctx;
    ctx.call_type = "information_gap_assess";
    ctx.plan_id = "p-off";
    auto outcome = llm.generateCall("ASSESS_PROMPT_OFF", -1, {}, ctx);
    expect(outcome.ok, "assess-off: mock generateCall ok");
    expect(!fs::exists(capturePath(env)), "assess-off: no capture file when unset");
}

void testAssessmentPromptAndResponseCaptured() {
    EnvGuard env("assess-on");
    setenv("THOTH_EXPERIMENTAL_PROMPT_CAPTURE", "1", 1);
    Config config;
    LLMInterface llm(LLMBackend::Ollama, &config);

    const std::string midPrompt = "MID_EPISODE_ASSESS_PROMPT_EEE";
    const std::string gapPrompt = "INFORMATION_GAP_ASSESS_PROMPT_FFF";
    const std::string midResponse = "{\"discovered\":\"mid\",\"goal_accomplished\":\"unclear\"}";
    const std::string gapResponse = "{\"discovered\":\"gap\",\"goal_accomplished\":\"no\"}";

    Thoth::RobustnessMockResponses::push(midResponse, "stop");
    Thoth::RobustnessMockResponses::push(gapResponse, "stop");

    std::string midId;
    std::string gapId;
    {
        Thoth::GenerationCallContext ctx;
        ctx.call_type = "mid_episode_assess";
        ctx.session_id = "s-assess";
        ctx.plan_id = "plan-assess";
        ctx.task_id = "task-assess";
        ctx.attempt = 1;
        auto o = llm.generateCall(midPrompt, -1, {}, ctx);
        expect(o.ok && !o.generation_id.empty(), "assess-on: mid_episode_assess generateCall");
        expect(o.text == midResponse, "assess-on: mid raw response unchanged");
        midId = o.generation_id;
    }
    {
        Thoth::GenerationCallContext ctx;
        ctx.call_type = "information_gap_assess";
        ctx.session_id = "s-assess";
        ctx.plan_id = "plan-assess";
        ctx.attempt = 1;
        auto o = llm.generateCall(gapPrompt, -1, {}, ctx);
        expect(o.ok && !o.generation_id.empty(), "assess-on: information_gap_assess generateCall");
        expect(o.text == gapResponse, "assess-on: gap raw response unchanged");
        gapId = o.generation_id;
    }

    auto lines = readLines(capturePath(env));
    expect(lines.size() == 4, "assess-on: prompt+response for each assessment call");
    if (lines.size() != 4)
        return;

    expect(lines[0]["event"] == "EXPERIMENTAL_PROMPT_CAPTURE", "assess-on: line0 prompt event");
    expect(lines[0]["call_type"] == "mid_episode_assess", "assess-on: line0 call_type");
    expect(lines[0]["prompt"] == midPrompt, "assess-on: line0 prompt exact");
    expect(lines[0]["prompt_sha256"] == Thoth::sha256Hex(midPrompt), "assess-on: line0 prompt sha");
    expect(lines[0]["generation_id"] == midId, "assess-on: line0 generation_id");
    expect(lines[0].contains("prompt"), "assess-on: prompt readers still see prompt");

    expect(lines[1]["event"] == "EXPERIMENTAL_RESPONSE_CAPTURE",
           "assess-on: line1 response event distinct");
    expect(lines[1]["call_type"] == "mid_episode_assess", "assess-on: line1 call_type");
    expect(lines[1]["generation_id"] == midId, "assess-on: response joins on generation_id");
    expect(lines[1]["response"] == midResponse, "assess-on: raw mid response exact");
    expect(lines[1]["response_sha256"] == Thoth::sha256Hex(midResponse),
           "assess-on: mid response sha");
    expect(lines[1]["prompt_sha256"] == Thoth::sha256Hex(midPrompt),
           "assess-on: response line keeps prompt sha join");
    expect(!lines[1].contains("prompt"), "assess-on: response line omits prompt field");
    expect(lines[1]["ok"] == true, "assess-on: mid ok");
    expect(lines[1]["finish_reason"] == "stop", "assess-on: mid finish_reason");

    expect(lines[2]["event"] == "EXPERIMENTAL_PROMPT_CAPTURE" &&
               lines[2]["call_type"] == "information_gap_assess" && lines[2]["prompt"] == gapPrompt,
           "assess-on: gap prompt exact");
    expect(lines[3]["event"] == "EXPERIMENTAL_RESPONSE_CAPTURE" &&
               lines[3]["generation_id"] == gapId && lines[3]["response"] == gapResponse,
           "assess-on: gap raw response exact");

    // Existing prompt-line readers that require event+prompt still succeed.
    int prompt_rows = 0;
    for (const auto& line : lines) {
        if (line.value("event", "") == "EXPERIMENTAL_PROMPT_CAPTURE" && line.contains("prompt") &&
            line.contains("prompt_sha256")) {
            ++prompt_rows;
        }
    }
    expect(prompt_rows == 2, "assess-on: two backward-compatible prompt rows");
}

bool existingPromptReaderAccepts(const nlohmann::json& row) {
    // Mirrors CV / Slice C / synthesis harvest readers: prompt rows keep
    // event=EXPERIMENTAL_PROMPT_CAPTURE and a prompt field. Response rows must
    // not be required to carry prompt text.
    if (row.value("event", "") != "EXPERIMENTAL_PROMPT_CAPTURE") {
        return false;
    }
    return row.contains("prompt") && row.contains("prompt_sha256") && row["prompt"].is_string() &&
           row["prompt_sha256"].is_string();
}

void testExistingReadersHandleResponseRecords() {
    EnvGuard env("readers");
    setenv("THOTH_EXPERIMENTAL_PROMPT_CAPTURE", "1", 1);
    Config config;
    LLMInterface llm(LLMBackend::Ollama, &config);

    Thoth::RobustnessMockResponses::push("plan-ok");
    Thoth::RobustnessMockResponses::push("synth-ok");
    Thoth::RobustnessMockResponses::push("{\"goal_accomplished\":\"no\"}", "stop");

    const std::string planPrompt = "READER_PLAN_PROMPT";
    const std::string synthPrompt = "READER_SYNTH_PROMPT [Verified computations]";
    const std::string assessPrompt = "READER_ASSESS_PROMPT";
    {
        Thoth::GenerationCallContext ctx;
        ctx.call_type = "plan";
        ctx.reflection = true;
        llm.generateCall(planPrompt, -1, {}, ctx);
    }
    {
        Thoth::GenerationCallContext ctx;
        ctx.call_type = "synthesis";
        llm.generateCall(synthPrompt, -1, {}, ctx);
    }
    {
        Thoth::GenerationCallContext ctx;
        ctx.call_type = "information_gap_assess";
        llm.generateCall(assessPrompt, -1, {}, ctx);
    }

    auto lines = readLines(capturePath(env));
    expect(lines.size() == 4, "readers: plan + synthesis prompt rows plus assessment pair");
    if (lines.size() != 4)
        return;

    int cv_prompt_hits = 0;
    int slice_c_plan_prompts = 0;
    int synthesis_prompt_rows = 0;
    int response_rows = 0;
    bool response_broke_prompt_reader = false;
    for (const auto& row : lines) {
        if (row.value("event", "") == "EXPERIMENTAL_RESPONSE_CAPTURE") {
            ++response_rows;
            if (existingPromptReaderAccepts(row) || row.contains("prompt")) {
                response_broke_prompt_reader = true;
            }
            continue;
        }
        if (existingPromptReaderAccepts(row) &&
            (row.value("call_type", "") == "plan" || row.value("call_type", "") == "synthesis" ||
             row.value("call_type", "") == "information_gap_assess")) {
            ++cv_prompt_hits;
        }
        if (row.value("call_type", "") == "plan" && row.value("reflection", false)) {
            const std::string prompt = row.value("prompt", "");
            if (prompt == planPrompt)
                ++slice_c_plan_prompts;
        }
        if (row.value("call_type", "") == "synthesis") {
            const std::string prompt = row.value("prompt", "");
            if (prompt.find("[Verified computations]") != std::string::npos) {
                ++synthesis_prompt_rows;
            }
        }
    }
    expect(response_rows == 1, "readers: one assessment response row present");
    expect(!response_broke_prompt_reader, "readers: response row is not treated as a prompt row");
    expect(cv_prompt_hits == 3, "readers: CV-style prompt predicate still finds prompt rows");
    expect(slice_c_plan_prompts == 1, "readers: Slice C plan/reflection prompt still readable");
    expect(synthesis_prompt_rows == 1, "readers: synthesis prompt delivery still readable");
}

void testAssessmentFailureResponseCaptured() {
    EnvGuard env("assess-fail");
    setenv("THOTH_EXPERIMENTAL_PROMPT_CAPTURE", "1", 1);
    Config config;
    LLMInterface llm(LLMBackend::Ollama, &config);
    Thoth::RobustnessMockResponses::pushFailure("assess-provider-down");
    Thoth::GenerationCallContext ctx;
    ctx.call_type = "information_gap_assess";
    ctx.plan_id = "p-fail";
    auto o = llm.generateCall("ASSESS_FAIL_PROMPT", -1, {}, ctx);
    expect(!o.ok, "assess-fail: generateCall not ok");
    auto lines = readLines(capturePath(env));
    expect(lines.size() == 2, "assess-fail: prompt and response lines");
    if (lines.size() != 2)
        return;
    expect(lines[0]["prompt"] == "ASSESS_FAIL_PROMPT", "assess-fail: prompt exact");
    expect(lines[1]["event"] == "EXPERIMENTAL_RESPONSE_CAPTURE", "assess-fail: response event");
    expect(lines[1]["ok"] == false, "assess-fail: ok false");
    expect(lines[1].value("error", "").find("assess-provider-down") != std::string::npos,
           "assess-fail: error recorded");
}

}  // namespace

int main() {
    testDefaultOffNoFile();
    testCapturePlanSynthesisEval();
    testRevisionCaptured();
    testDefaultOffAssessmentNoFile();
    testAssessmentPromptAndResponseCaptured();
    testExistingReadersHandleResponseRecords();
    testAssessmentFailureResponseCaptured();
    if (g_failures > 0) {
        std::cerr << g_failures << " experimental prompt capture assertion(s) failed\n";
        return 1;
    }
    std::cout << "All experimental prompt capture regressions passed\n";
    return 0;
}
