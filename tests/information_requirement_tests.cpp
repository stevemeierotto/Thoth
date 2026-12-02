/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — Observe-only Stage 2 → information_requirements projection tests
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#include "config.h"
#include "experience_evaluation.h"
#include "information_requirement.h"
#include "memory.h"
#include "trajectory.h"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>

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
    const char* prev_workspace = nullptr;
    const char* prev_logs = nullptr;
    std::string root;
    explicit EnvGuard(const std::string& name) {
        prev_workspace = std::getenv("THOTH_WORKSPACE_PATH");
        prev_logs = std::getenv("THOTH_LOGS_PATH");
        root = "/tmp/thoth-ir-proj-" + name;
        fs::remove_all(root);
        fs::create_directories(root + "/workspace");
        fs::create_directories(root + "/logs");
        setenv("THOTH_WORKSPACE_PATH", (root + "/workspace").c_str(), 1);
        setenv("THOTH_LOGS_PATH", (root + "/logs").c_str(), 1);
    }
    ~EnvGuard() {
        if (prev_workspace) setenv("THOTH_WORKSPACE_PATH", prev_workspace, 1);
        else unsetenv("THOTH_WORKSPACE_PATH");
        if (prev_logs) setenv("THOTH_LOGS_PATH", prev_logs, 1);
        else unsetenv("THOTH_LOGS_PATH");
        fs::remove_all(root);
    }
};

bool hasInventedFields(const nlohmann::json& item) {
    return item.contains("justification") || item.contains("affected_decision")
           || item.contains("epistemic_class") || item.contains("epistemic_classification");
}

}  // namespace

int main() {
    // IR-02-style: unresolved after attempt → one provisional projected item.
    {
        nlohmann::json capture = nlohmann::json::object();
        const std::string ir02 =
            "{\"outcome_quality\":{\"polarity\":\"mixed\",\"confidence\":\"medium\","
            "\"rationale\":\"partial synthesis\"},"
            "\"learning_value\":{\"polarity\":\"positive\",\"confidence\":\"medium\","
            "\"rationale\":\"reusable gap signal\"},"
            "\"goal_satisfaction\":{\"polarity\":\"negative\",\"confidence\":\"high\","
            "\"rationale\":\"core mechanism still unknown\"},"
            "\"unresolved_reason\":\"Need the specific molecular mechanism of autophagy "
            "initiation under nutrient stress\","
            "\"further_reasoning_productive\":\"yes\","
            "\"next_action_or_blocker\":\"Retrieve mechanism-focused literature\","
            "\"next_capability\":\"retrieval\"}";
        expect(Thoth::ExperienceEvaluation::applyAutonomousInferResult(
                   capture, "traj-ir02", ir02, 1000),
               "IR-02: Stage 2 infer applies");
        expect(capture.contains("information_requirements")
                   && capture["information_requirements"].is_object(),
               "IR-02: information_requirements envelope present");
        const auto& env = capture["information_requirements"];
        expect(env.value("scope", "")
                   == Thoth::InformationRequirement::kScopePostAttemptStage2,
               "IR-02: scope is post-attempt Stage 2 only");
        expect(env.contains("items") && env["items"].is_array() && env["items"].size() == 1,
               "IR-02: exactly one projected item");
        const auto& item = env["items"][0];
        expect(item.value("status", "") == "provisional", "IR-02: status provisional");
        expect(item.value("statement", "").find("autophagy") != std::string::npos,
               "IR-02: statement is unresolved_reason verbatim");
        expect(item["source"].value("kind", "") == "stage2_assessment",
               "IR-02: source kind stage2_assessment");
        expect(item["source"].value("trajectory_id", "") == "traj-ir02",
               "IR-02: trajectory provenance");
        expect(item["provenance"].value("kind", "") == "projected_from_goal_progress",
               "IR-02: provenance kind");
        expect(item.value("next_action_or_blocker", "").find("literature") != std::string::npos,
               "IR-02: next_action copied when present");
        expect(item.value("next_capability", "") == "retrieval",
               "IR-02: next_capability copied when present");
        expect(!hasInventedFields(item), "IR-02: no invented justification/decision/class");
    }

    // IR-03-style: different unresolved statement still projects faithfully.
    {
        nlohmann::json capture = nlohmann::json::object();
        const std::string ir03 =
            "{\"outcome_quality\":{\"polarity\":\"positive\",\"confidence\":\"medium\","
            "\"rationale\":\"readable summary\"},"
            "\"learning_value\":{\"polarity\":\"mixed\",\"confidence\":\"low\","
            "\"rationale\":\"thin\"},"
            "\"goal_satisfaction\":{\"polarity\":\"negative\",\"confidence\":\"medium\","
            "\"rationale\":\"comparison criteria missing\"},"
            "\"unresolved_reason\":\"Missing head-to-head comparison criteria for "
            "candidate treatments\","
            "\"further_reasoning_productive\":\"unknown\","
            "\"next_action_or_blocker\":\"Obtain comparative endpoints\","
            "\"next_capability\":\"retrieval\"}";
        expect(Thoth::ExperienceEvaluation::applyAutonomousInferResult(
                   capture, "traj-ir03", ir03, 2000),
               "IR-03: Stage 2 infer applies");
        expect(capture["information_requirements"]["items"].size() == 1, "IR-03: one item");
        const auto& item = capture["information_requirements"]["items"][0];
        expect(item.value("statement", "").find("head-to-head") != std::string::npos,
               "IR-03: statement preserved");
        expect(item.value("status", "") == "provisional", "IR-03: provisional only");
        expect(!hasInventedFields(item), "IR-03: no invented fields");
        expect(!item.contains("lifecycle_transition"),
               "IR-03: unused lifecycle transitions deferred");
    }

    // Satisfied control: positive goal_satisfaction, empty unresolved → no projection.
    {
        nlohmann::json capture = nlohmann::json::object();
        const std::string satisfied =
            "{\"outcome_quality\":{\"polarity\":\"positive\",\"confidence\":\"high\","
            "\"rationale\":\"complete\"},"
            "\"learning_value\":{\"polarity\":\"positive\",\"confidence\":\"medium\","
            "\"rationale\":\"ok\"},"
            "\"goal_satisfaction\":{\"polarity\":\"positive\",\"confidence\":\"high\","
            "\"rationale\":\"goal met\"},"
            "\"unresolved_reason\":\"\","
            "\"further_reasoning_productive\":\"no\","
            "\"next_action_or_blocker\":\"\","
            "\"next_capability\":\"none\"}";
        expect(Thoth::ExperienceEvaluation::applyAutonomousInferResult(
                   capture, "traj-satisfied", satisfied, 3000),
               "satisfied: Stage 2 infer applies");
        expect(capture["evaluation"]["goal_satisfaction"].value("polarity", "") == "positive",
               "satisfied: GS positive");
        // Empty unresolved_reason → Stage 2 may still store provisional progress;
        // projection must not invent a requirement.
        const bool no_items =
            !capture.contains("information_requirements")
            || !capture["information_requirements"].contains("items")
            || capture["information_requirements"]["items"].empty();
        expect(no_items, "satisfied: no information_requirements items");
    }

    // Idempotence: second apply / explicit rematch does not duplicate.
    {
        nlohmann::json capture = nlohmann::json::object();
        const std::string body =
            "{\"outcome_quality\":{\"polarity\":\"mixed\",\"confidence\":\"low\","
            "\"rationale\":\"a\"},"
            "\"learning_value\":{\"polarity\":\"unknown\",\"confidence\":\"low\","
            "\"rationale\":\"b\"},"
            "\"goal_satisfaction\":{\"polarity\":\"negative\",\"confidence\":\"medium\","
            "\"rationale\":\"c\"},"
            "\"unresolved_reason\":\"Need dosage schedule for drug X\","
            "\"further_reasoning_productive\":\"yes\","
            "\"next_action_or_blocker\":\"Look up schedule\"}";
        expect(Thoth::ExperienceEvaluation::applyAutonomousInferResult(
                   capture, "traj-idem", body, 4000),
               "idem: first apply");
        expect(capture["information_requirements"]["items"].size() == 1, "idem: one after first");
        expect(!Thoth::ExperienceEvaluation::applyAutonomousInferResult(
                   capture, "traj-idem", body, 4001),
               "idem: second Stage 2 apply rejected (evidence key)");
        expect(capture["information_requirements"]["items"].size() == 1,
               "idem: still one after rejected re-apply");
        expect(!Thoth::InformationRequirement::mergeProjectedFromStage2(
                   capture, "traj-idem", 4002),
               "idem: explicit rematch returns false");
        expect(capture["information_requirements"]["items"].size() == 1,
               "idem: still one after rematch");
    }

    // Persistence via existing trajectory evaluation save path.
    {
        EnvGuard env("persist");
        Config config;
        config.database_path = env.root + "/workspace/memory.db";
        Memory memory(config);

        Thoth::Trajectory t;
        t.trajectory_id = "traj-ir-persist";
        t.goal = "Find mechanism";
        t.final_status = PlanStatus::COMPLETED;
        t.success_score = 0.8f;
        t.capture_present = true;
        t.capture = nlohmann::json::object();

        Memory::CognateTrajectoryRecord row;
        row.trajectory_id = t.trajectory_id;
        row.goal = t.goal;
        row.trajectory_json = t.to_json().dump();
        row.success_score = t.success_score;
        row.plan_origin = "model";
        expect(memory.saveTrajectory(row), "persist: seed mechanical traj");

        nlohmann::json traj_json = t.to_json();
        nlohmann::json& capture = traj_json["capture"];
        if (!capture.is_object()) capture = nlohmann::json::object();
        const std::string body =
            "{\"outcome_quality\":{\"polarity\":\"mixed\",\"confidence\":\"medium\","
            "\"rationale\":\"partial\"},"
            "\"learning_value\":{\"polarity\":\"positive\",\"confidence\":\"low\","
            "\"rationale\":\"gap\"},"
            "\"goal_satisfaction\":{\"polarity\":\"negative\",\"confidence\":\"high\","
            "\"rationale\":\"open\"},"
            "\"unresolved_reason\":\"Need ULK1 activation evidence under starvation\","
            "\"further_reasoning_productive\":\"yes\","
            "\"next_action_or_blocker\":\"Retrieve ULK1 papers\","
            "\"next_capability\":\"retrieval\"}";
        expect(Thoth::ExperienceEvaluation::applyAutonomousInferResult(
                   capture, t.trajectory_id, body, 5000),
               "persist: apply Stage 2 + project");
        traj_json["capture"] = capture;
        traj_json["capture_present"] = true;
        expect(memory.saveTrajectoryEvaluationJson(t.trajectory_id, traj_json.dump()),
               "persist: saveTrajectoryEvaluationJson");

        const auto loaded = memory.loadTrajectory(t.trajectory_id);
        expect(loaded.has_value(), "persist: reload trajectory row");
        if (loaded) {
            nlohmann::json reloaded = nlohmann::json::parse(loaded->trajectory_json);
            expect(reloaded.contains("capture") && reloaded["capture"].is_object(),
                   "persist: capture object present");
            const auto& cap = reloaded["capture"];
            expect(cap.contains("information_requirements"),
                   "persist: envelope survives reload");
            expect(cap["information_requirements"]["items"].size() == 1,
                   "persist: item survives reload");
            expect(cap["information_requirements"]["items"][0].value("statement", "").find("ULK1")
                       != std::string::npos,
                   "persist: statement intact after reload");
            expect(cap["evaluation"]["goal_progress"].value("unresolved_reason", "").find("ULK1")
                       != std::string::npos,
                   "persist: Stage 2 progress intact (backward compatible)");
        }
    }

    // Direct helper: empty progress / missing evaluation → no-op.
    {
        nlohmann::json empty = nlohmann::json::object();
        expect(!Thoth::InformationRequirement::mergeProjectedFromStage2(empty, "t", 1),
               "helper: empty capture no-op");
        nlohmann::json with_eval = {{"evaluation", {{"goal_progress", {{"status", "unevaluated"}}}}}};
        expect(!Thoth::InformationRequirement::mergeProjectedFromStage2(with_eval, "t", 1),
               "helper: unevaluated progress no-op");
    }

    if (g_failures > 0) {
        std::cerr << g_failures << " failure(s)\n";
        return 1;
    }
    std::cout << "All information_requirement tests passed\n";
    return 0;
}
