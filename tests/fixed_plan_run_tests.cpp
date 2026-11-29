/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — experimental fixed-plan execution regression tests
 *
 * Each CTest invocation runs one case in a fresh process.
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#include "../external/basic_agent/include/config.h"
#include "../external/basic_agent/include/embedding_engine.h"
#include "../external/basic_agent/include/executive_controller.h"
#include "../external/basic_agent/include/fixed_evidence_containment.h"
#include "../external/basic_agent/include/fixed_evidence_goal_run.h"
#include "../external/basic_agent/include/fixed_plan_run.h"
#include "../external/basic_agent/include/index_manager.h"
#include "../external/basic_agent/include/iplanner.h"
#include "../external/basic_agent/include/llm_interface.h"
#include "../external/basic_agent/include/memory.h"
#include "../external/basic_agent/include/plan.h"
#include "../external/basic_agent/include/rag.h"
#include "../external/basic_agent/include/robustness_mock_responses.h"
#include "../external/basic_agent/include/tools.h"
#include "../external/basic_agent/include/trajectory.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {

std::atomic<int> g_plans_created_by_planner{0};
std::atomic<int> g_plan_created_events{0};
nlohmann::json g_last_plan_created_meta = nlohmann::json::object();

PlanStep toolStep() {
    PlanStep step;
    step.step_id = "goal-tool";
    step.description = "tool step";
    step.type = StepType::TOOL;
    step.payload = {{"tool", "web_scrape"}};
    step.failure_policy.max_retries = 0;
    step.failure_policy.revise_plan_on_failure = false;
    return step;
}

class CountingPlanner : public IPlanner {
public:
    Plan create_plan(const std::string& goal) override {
        g_plans_created_by_planner.fetch_add(1);
        Plan plan;
        plan.plan_id = "live-planner-plan";
        plan.goal = goal;
        plan.status = PlanStatus::ACTIVE;
        plan.steps.push_back(toolStep());
        return plan;
    }
    Plan revise_plan(const Plan& existing_plan, const nlohmann::json&) override {
        return existing_plan;
    }
};

class ProbeTool : public ITool {
public:
    std::string name() const override { return "web_scrape"; }
    std::string description() const override { return "probe"; }
    nlohmann::json input_schema() const override {
        return {{"type", "object"}, {"additionalProperties", true}};
    }
    bool requires_confirmation() const override { return false; }
    nlohmann::json execute(const nlohmann::json&) const override {
        return {{"status", "success"}};
    }
};

void fail(const std::string& message) {
    std::cerr << message << "\n";
}

bool writeFile(const std::filesystem::path& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        return false;
    }
    out << text;
    return out.good();
}

std::string makeValidPlanJson(const std::string& goal) {
    nlohmann::json root = {
        {"plan_id", "fixed-plan-experimental"},
        {"goal", goal},
        {"current_index", 0},
        {"status", static_cast<int>(PlanStatus::ACTIVE)},
        {"reflection_pending", false},
        {"reflection_count", 0},
        {"steps",
         nlohmann::json::array(
             {{{"step_id", "retrieve-evidence"},
               {"description", "Retrieve evidence"},
               {"type", static_cast<int>(StepType::RETRIEVAL)},
               {"status", static_cast<int>(StepStatus::PENDING)},
               {"retry_count", 0},
               {"started_at_ms", 0},
               {"completed_at_ms", 0},
               {"depends_on", nlohmann::json::array()},
               {"payload", {{"query", "case evidence query"}, {"top_k", 5}}},
               {"failure_policy",
                {{"max_retries", 0},
                 {"abort_on_failure", false},
                 {"revise_plan_on_failure", false}}},
               {"result", nlohmann::json::object()}},
              {{"step_id", "synthesize-answer"},
               {"description", "Synthesize answer"},
               {"type", static_cast<int>(StepType::LLM)},
               {"status", static_cast<int>(StepStatus::PENDING)},
               {"retry_count", 0},
               {"started_at_ms", 0},
               {"completed_at_ms", 0},
               {"depends_on", nlohmann::json::array({"retrieve-evidence"})},
               {"payload", {{"prompt", "Answer from evidence only."}}},
               {"failure_policy",
                {{"max_retries", 0},
                 {"abort_on_failure", false},
                 {"revise_plan_on_failure", false}}},
               {"result", nlohmann::json::object()}}})}};
    return root.dump(2);
}

struct Harness {
    std::filesystem::path dir;
    Config config;
    std::shared_ptr<Memory> memory;
    std::shared_ptr<ToolRegistry> registry;
    std::shared_ptr<CountingPlanner> planner;
    std::unique_ptr<Thoth::ExecutiveController> controller;

    explicit Harness(const std::string& label) {
        dir = std::filesystem::temp_directory_path() / "thoth_fixed_plan" / label;
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir);
        setenv("THOTH_WORKSPACE_PATH", dir.c_str(), 1);
        setenv("THOTH_LOGS_PATH", (dir / "logs").c_str(), 1);
        config.database_path = (dir / "memory.db").string();
        memory = std::make_shared<Memory>(config);
        registry = std::make_shared<ToolRegistry>();
        registry->registerTool(std::make_unique<ProbeTool>());
        planner = std::make_shared<CountingPlanner>();
        controller = std::make_unique<Thoth::ExecutiveController>(planner, registry, nullptr, memory);
        controller->set_max_reflections(0);
        controller->set_event_callback([](const ControllerEvent& event) {
            if (event.type == EventType::PLAN_CREATED) {
                g_plan_created_events.fetch_add(1);
                g_last_plan_created_meta = event.metadata;
            }
        });
    }

    ~Harness() {
        controller.reset();
        std::filesystem::remove_all(dir);
    }
};

bool testValidBypassesPlanner() {
    if (Thoth::FixedEvidenceContainment::enabled()) {
        fail("valid: containment started enabled");
        return false;
    }
    Harness harness("valid");
    g_plans_created_by_planner.store(0);
    g_plan_created_events.store(0);
    g_last_plan_created_meta = nlohmann::json::object();

    const std::string goal = "diagnose the historical case";
    const auto goal_path = harness.dir / "goal.txt";
    const auto plan_path = harness.dir / "plan.json";
    if (!writeFile(goal_path, goal + "\n") || !writeFile(plan_path, makeValidPlanJson(goal))) {
        fail("valid: could not write fixtures");
        return false;
    }

    std::string error;
    std::string state;
    const bool ok = Thoth::runFixedEvidenceGoalFileWithOptionalFixedPlan(
        *harness.controller,
        goal_path.string(),
        harness.dir.string(),
        plan_path.string(),
        error,
        state);

    // Return contract: true means a terminal state was reached, not COMPLETED.
    if (!ok) {
        fail("valid: run failed: " + error + " state=" + state);
        return false;
    }
    if (state != "COMPLETED" && state != "FAILED" && state != "ABORTED") {
        fail("valid: unexpected terminal_state=" + state);
        return false;
    }
    if (g_plans_created_by_planner.load() != 0) {
        fail("valid: live planner create_plan was called");
        return false;
    }
    if (g_plan_created_events.load() != 1) {
        fail("valid: expected one PLAN_CREATED event");
        return false;
    }
    if (!g_last_plan_created_meta.value("fixed_plan", false)
        || g_last_plan_created_meta.value("fixed_plan_sha256", "").empty()
        || g_last_plan_created_meta.value("retrieval_query", "") != "case evidence query"
        || g_last_plan_created_meta.value("synthesis_task", "") != "Answer from evidence only.") {
        fail("valid: PLAN_CREATED metadata missing fixed-plan audit fields: "
             + g_last_plan_created_meta.dump());
        return false;
    }
    if (!Thoth::FixedEvidenceContainment::enabled()) {
        fail("valid: fixed-evidence containment was not enabled");
        return false;
    }
    return true;
}

bool testInvalidFailsClosed() {
    if (Thoth::FixedEvidenceContainment::enabled()) {
        fail("invalid: containment started enabled");
        return false;
    }
    Harness harness("invalid");
    g_plans_created_by_planner.store(0);
    g_plan_created_events.store(0);

    const std::string goal = "diagnose the historical case";
    const auto goal_path = harness.dir / "goal.txt";
    const auto plan_path = harness.dir / "bad_plan.json";
    if (!writeFile(goal_path, goal + "\n")
        || !writeFile(plan_path, "{\"plan_id\":\"x\",\"goal\":\"other goal\",\"steps\":[]}")) {
        fail("invalid: could not write fixtures");
        return false;
    }

    std::string error;
    std::string state;
    const bool ok = Thoth::runFixedEvidenceGoalFileWithOptionalFixedPlan(
        *harness.controller,
        goal_path.string(),
        harness.dir.string(),
        plan_path.string(),
        error,
        state);

    if (ok) {
        fail("invalid: expected fail-closed rejection");
        return false;
    }
    if (error.find("fixed plan") == std::string::npos) {
        fail("invalid: unexpected error: " + error);
        return false;
    }
    if (g_plans_created_by_planner.load() != 0) {
        fail("invalid: live planner create_plan was called after rejection");
        return false;
    }
    if (g_plan_created_events.load() != 0) {
        fail("invalid: PLAN_CREATED emitted for rejected plan");
        return false;
    }
    if (Thoth::FixedEvidenceContainment::enabled()) {
        fail("invalid: containment enabled despite rejected plan");
        return false;
    }
    if (!state.empty()) {
        fail("invalid: terminal_state should stay empty on reject");
        return false;
    }
    return true;
}

bool testAbsentKeepsLivePlanning() {
    if (Thoth::FixedEvidenceContainment::enabled()) {
        fail("absent: containment started enabled");
        return false;
    }
    Harness harness("absent");
    g_plans_created_by_planner.store(0);
    g_plan_created_events.store(0);
    g_last_plan_created_meta = nlohmann::json::object();

    const auto goal_path = harness.dir / "goal.txt";
    if (!writeFile(goal_path, "ordinary fixed-evidence goal\n")) {
        fail("absent: could not write goal");
        return false;
    }

    std::string error;
    std::string state;
    const bool ok = Thoth::runFixedEvidenceGoalFileWithOptionalFixedPlan(
        *harness.controller,
        goal_path.string(),
        harness.dir.string(),
        "",
        error,
        state);

    // Ordinary fixed-evidence (no plan): live create_plan; ok means terminal.
    if (!ok || state != "FAILED") {
        fail("absent: expected ordinary contained failure, ok=" + std::to_string(ok)
             + " state=" + state + " error=" + error);
        return false;
    }
    if (Thoth::fixedEvidenceExecutionSucceeded(ok, state)) {
        fail("absent: FAILED must not count as successful execution");
        return false;
    }
    if (g_plans_created_by_planner.load() != 1) {
        fail("absent: expected exactly one live create_plan call");
        return false;
    }
    if (g_last_plan_created_meta.value("fixed_plan", false)) {
        fail("absent: PLAN_CREATED unexpectedly marked fixed_plan");
        return false;
    }
    if (!Thoth::FixedEvidenceContainment::enabled()) {
        fail("absent: containment should still enable for ordinary fixed-evidence path");
        return false;
    }
    return true;
}

bool waitForTraj(Memory& memory, const std::string& traj_id, std::chrono::milliseconds budget) {
    const auto deadline = std::chrono::steady_clock::now() + budget;
    while (std::chrono::steady_clock::now() < deadline) {
        if (memory.loadTrajectory(traj_id).has_value()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return memory.loadTrajectory(traj_id).has_value();
}

bool testFixedPlanSpineCompletion() {
    // Deterministic RETRIEVAL→LLM through the standard admitted loop with TfIdf
    // retrieval and scripted LLM (synthesis + Stage 2 eval + Stage 3.1 skeleton).
    const auto dir =
        std::filesystem::temp_directory_path() / "thoth_fixed_plan" / "spine";
    std::filesystem::remove_all(dir);
    const auto evidence = dir / "evidence";
    std::filesystem::create_directories(evidence);
    setenv("THOTH_WORKSPACE_PATH", dir.c_str(), 1);
    setenv("THOTH_LOGS_PATH", (dir / "logs").c_str(), 1);
    unsetenv("THOTH_EMBED_STRICT");
    Thoth::RobustnessMockResponses::reset();

    const std::string goal = "diagnose the historical case";
    const std::string evidence_text =
        "bootloader failure case evidence: GRUB stage shows uniquealphatoken "
        "and volume group rename can hide the boot LV.";
    if (!writeFile(evidence / "case.md", evidence_text)
        || !writeFile(dir / "goal.txt", goal + "\n")
        || !writeFile(dir / "plan.json", makeValidPlanJson(goal))) {
        fail("spine: could not write fixtures");
        return false;
    }

    Config config;
    config.database_path = (dir / "memory.db").string();
    auto memory = std::make_shared<Memory>(config);
    memory->setActiveSessionId("fixed-plan-spine");

    auto engine = std::make_unique<EmbeddingEngine>(EmbeddingEngine::Method::TfIdf, &config);
    engine->updateVocabulary(evidence_text);
    engine->updateVocabulary("case evidence query");
    engine->updateVocabulary(goal);
    auto index = std::make_unique<IndexManager>(engine.get());
    const std::string evidence_path =
        std::filesystem::absolute(evidence / "case.md").lexically_normal().string();
    index->indexFile(evidence_path);
    auto rag = std::make_shared<RAGPipeline>(std::move(engine), index.get(), &config, memory.get());

    auto registry = std::make_shared<ToolRegistry>();
    auto planner = std::make_shared<CountingPlanner>();
    g_plans_created_by_planner.store(0);
    g_plan_created_events.store(0);
    g_last_plan_created_meta = nlohmann::json::object();

    LLMInterface llm(LLMBackend::Ollama, &config);
    const std::string synthesis =
        "The uniquealphatoken evidence shows a bootloader failure where an "
        "unrelated LV rename can hide the boot LV.";
    const std::string eval_json =
        "{\"outcome_quality\":{\"polarity\":\"positive\",\"confidence\":\"medium\","
        "\"rationale\":\"met the diagnostic goal\"},"
        "\"learning_value\":{\"polarity\":\"positive\",\"confidence\":\"low\","
        "\"rationale\":\"reusable bootloader pattern\"}}";
    Thoth::RobustnessMockResponses::push(synthesis, "stop");
    Thoth::RobustnessMockResponses::push(eval_json);
    Thoth::RobustnessMockResponses::push("{\"reasoning_skeletons\":[]}");

    auto controller = std::make_unique<Thoth::ExecutiveController>(
        planner, registry, rag, memory);
    controller->set_config(&config);
    controller->set_llm_interface(&llm);
    controller->set_session_id("fixed-plan-spine");
    controller->set_max_reflections(0);
    controller->set_event_callback([](const ControllerEvent& event) {
        if (event.type == EventType::PLAN_CREATED) {
            g_plan_created_events.fetch_add(1);
            g_last_plan_created_meta = event.metadata;
        }
    });

    std::string error;
    std::string state;
    const bool reached = Thoth::runFixedEvidenceGoalFileWithOptionalFixedPlan(
        *controller,
        (dir / "goal.txt").string(),
        evidence.string(),
        (dir / "plan.json").string(),
        error,
        state);

    if (!Thoth::fixedEvidenceExecutionSucceeded(reached, state)) {
        fail("spine: expected successful COMPLETED execution, reached="
             + std::to_string(reached) + " state=" + state + " error=" + error);
        return false;
    }
    if (g_plans_created_by_planner.load() != 0) {
        fail("spine: live planner create_plan was called");
        return false;
    }
    if (!g_last_plan_created_meta.value("fixed_plan", false)) {
        fail("spine: PLAN_CREATED missing fixed_plan metadata");
        return false;
    }

    const std::string plan_id = controller->get_current_plan().plan_id;
    const std::string traj_id = "traj-" + plan_id;
    if (!waitForTraj(*memory, traj_id, std::chrono::seconds(8))) {
        fail("spine: trajectory not durable: " + traj_id);
        return false;
    }
    const auto row = memory->loadTrajectory(traj_id);
    Thoth::Trajectory traj;
    try {
        traj = Thoth::Trajectory::from_json(nlohmann::json::parse(row->trajectory_json));
    } catch (const std::exception& ex) {
        fail(std::string("spine: trajectory parse failed: ") + ex.what());
        return false;
    }
    if (!traj.capture_present) {
        fail("spine: Stage 1 capture_present missing");
        return false;
    }
    if (!traj.capture.contains("mechanical_completion")) {
        fail("spine: Stage 1 mechanical_completion missing: " + traj.capture.dump());
        return false;
    }
    if (!traj.capture.contains("evaluation")) {
        fail("spine: Stage 2 evaluation envelope missing");
        return false;
    }
    const auto& ev = traj.capture["evaluation"];
    if (ev["outcome_quality"].value("status", "") != "provisional"
        || ev["outcome_quality"].value("polarity", "") != "positive"
        || ev["outcome_quality"]["provenance"].value("kind", "") != "model_assessment") {
        fail("spine: Stage 2 outcome not provisional/positive model_assessment: "
             + ev.dump());
        return false;
    }
    bool saw_infer = false;
    for (const auto& h : ev["history"]) {
        if (h.value("trigger", "") == "autonomous_infer") {
            saw_infer = true;
        }
    }
    if (!saw_infer) {
        fail("spine: Stage 2 autonomous_infer history missing");
        return false;
    }
    if (!(traj.success_score > 0.0f)) {
        fail("spine: expected positive mechanical success_score");
        return false;
    }

    controller.reset();
    std::filesystem::remove_all(dir);
    Thoth::RobustnessMockResponses::reset();
    return true;
}

struct ChildResult {
    int exit_code = -1;
    std::string output;
    bool timed_out = false;
};

ChildResult runEngine(const std::string& binary,
                      const std::vector<std::string>& args,
                      const std::filesystem::path& workspace) {
    ChildResult result;
    int pipes[2];
    if (pipe(pipes) != 0) {
        result.output = "pipe failed";
        return result;
    }
    const pid_t pid = fork();
    if (pid < 0) {
        close(pipes[0]);
        close(pipes[1]);
        result.output = "fork failed";
        return result;
    }
    if (pid == 0) {
        setenv("THOTH_WORKSPACE_PATH", workspace.c_str(), 1);
        setenv("THOTH_LOGS_PATH", (workspace / "logs").string().c_str(), 1);
        unsetenv("THOTH_LOG_CONFIG");
        dup2(pipes[1], STDOUT_FILENO);
        dup2(pipes[1], STDERR_FILENO);
        close(pipes[0]);
        close(pipes[1]);
        std::vector<char*> argv;
        argv.push_back(const_cast<char*>(binary.c_str()));
        for (const auto& arg : args) {
            argv.push_back(const_cast<char*>(arg.c_str()));
        }
        argv.push_back(nullptr);
        execv(binary.c_str(), argv.data());
        _exit(127);
    }

    close(pipes[1]);
    const int flags = fcntl(pipes[0], F_GETFL, 0);
    fcntl(pipes[0], F_SETFL, flags | O_NONBLOCK);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    bool exited = false;
    int status = 0;
    while (std::chrono::steady_clock::now() < deadline) {
        pollfd fd {};
        fd.fd = pipes[0];
        fd.events = POLLIN;
        poll(&fd, 1, 100);
        char buf[1024];
        while (true) {
            const ssize_t n = read(pipes[0], buf, sizeof(buf));
            if (n > 0) {
                result.output.append(buf, static_cast<std::size_t>(n));
            } else {
                break;
            }
        }
        const pid_t waited = waitpid(pid, &status, WNOHANG);
        if (waited == pid) {
            exited = true;
            break;
        }
    }
    if (!exited) {
        kill(pid, SIGKILL);
        waitpid(pid, &status, 0);
        result.timed_out = true;
    }
    char buf[1024];
    while (true) {
        const ssize_t n = read(pipes[0], buf, sizeof(buf));
        if (n > 0) {
            result.output.append(buf, static_cast<std::size_t>(n));
        } else {
            break;
        }
    }
    close(pipes[0]);
    if (WIFEXITED(status)) {
        result.exit_code = WEXITSTATUS(status);
    }
    return result;
}

bool testCliRejects(const std::string& binary) {
    if (binary.empty() || !std::filesystem::is_regular_file(binary)) {
        fail("cli: engine binary missing");
        return false;
    }
    const auto dir = std::filesystem::temp_directory_path() / "thoth_fixed_plan" / "cli";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);

    writeFile(dir / "goal.txt", "diagnose the historical case\n");
    writeFile(dir / "bad.json", "{\"goal\":\"nope\",\"steps\":[]}");
    writeFile(dir / "good.json", makeValidPlanJson("diagnose the historical case"));

    const auto alone = runEngine(binary,
                                 {"--fixed-plan", (dir / "good.json").string()},
                                 dir);
    if (alone.timed_out || alone.exit_code == 0
        || alone.output.find("requires --fixed-evidence-goal") == std::string::npos
        || alone.output.find("BasicAgentPlugin") != std::string::npos) {
        fail("cli: --fixed-plan alone should reject before engine start\n" + alone.output);
        std::filesystem::remove_all(dir);
        return false;
    }

    const auto bad = runEngine(
        binary,
        {"--fixed-evidence-goal",
         (dir / "goal.txt").string(),
         "--evidence-directory",
         dir.string(),
         "--fixed-plan",
         (dir / "bad.json").string()},
        dir);
    if (bad.timed_out || bad.exit_code == 0
        || bad.output.find("fixed plan") == std::string::npos
        || bad.output.find("FIXED_EVIDENCE_GOAL") != std::string::npos
        || bad.output.find("BasicAgentPlugin") != std::string::npos) {
        fail("cli: invalid fixed plan should fail closed before engine start\n" + bad.output);
        std::filesystem::remove_all(dir);
        return false;
    }

    const auto help = runEngine(binary, {"--help"}, dir);
    const bool help_ok = !help.timed_out && help.exit_code == 0
        && help.output.find("--fixed-plan") != std::string::npos;
    if (!help_ok) {
        fail("cli: help missing --fixed-plan\n" + help.output);
    }
    std::filesystem::remove_all(dir);
    return help_ok;
}

bool testValidateHelpers() {
    const std::string goal = "diagnose the historical case";
    Plan valid = Plan::from_json(nlohmann::json::parse(makeValidPlanJson(goal)));
    std::string error;
    if (!Thoth::validateFixedExperimentalPlan(valid, goal, error)) {
        fail("helpers: valid plan rejected: " + error);
        return false;
    }
    Plan wrong = valid;
    wrong.goal = "different";
    if (Thoth::validateFixedExperimentalPlan(wrong, goal, error)
        || error.find("does not match") == std::string::npos) {
        fail("helpers: mismatched goal not rejected: " + error);
        return false;
    }
    Plan one_step = valid;
    one_step.steps.pop_back();
    if (Thoth::validateFixedExperimentalPlan(one_step, goal, error)
        || error.find("exactly two steps") == std::string::npos) {
        fail("helpers: short plan not rejected: " + error);
        return false;
    }
    if (Thoth::fixedEvidenceExecutionSucceeded(false, "COMPLETED")
        || Thoth::fixedEvidenceExecutionSucceeded(true, "FAILED")
        || Thoth::fixedEvidenceExecutionSucceeded(true, "ABORTED")
        || !Thoth::fixedEvidenceExecutionSucceeded(true, "COMPLETED")) {
        fail("helpers: fixedEvidenceExecutionSucceeded contract mismatch");
        return false;
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: thoth-fixed-plan-run-tests "
                     "<valid|invalid|absent|cli|helpers|spine> [engine]\n";
        return 2;
    }
    const std::string id = argv[1];
    bool ok = false;
    if (id == "valid") ok = testValidBypassesPlanner();
    else if (id == "invalid") ok = testInvalidFailsClosed();
    else if (id == "absent") ok = testAbsentKeepsLivePlanning();
    else if (id == "cli") ok = testCliRejects(argc >= 3 ? argv[2] : "");
    else if (id == "helpers") ok = testValidateHelpers();
    else if (id == "spine") ok = testFixedPlanSpineCompletion();
    else {
        std::cerr << "unknown case: " << id << "\n";
        return 2;
    }
    return ok ? 0 : 1;
}
