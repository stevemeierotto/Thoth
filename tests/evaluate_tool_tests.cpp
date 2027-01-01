/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — Stage 1 evaluate tool unit tests
 *
 * Licensed under the MIT License (see LICENSE in the project root)
 */

#include "config.h"
#include "evaluate_tool.h"
#include "tools.h"

#include <iostream>
#include <limits>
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

nlohmann::json ops(const nlohmann::json& operations) {
    return nlohmann::json{{"operations", operations}};
}

}  // namespace

int main() {
    EvaluateTool tool;
    Config cfg;
    auto& registry = ToolRegistry::instance();
    registry.setConfig(&cfg);

    // Registration: evaluate is present for execution.
    {
        bool found = false;
        for (const ITool* t : registry.getAvailableTools()) {
            if (t && t->name() == EvaluateTool::kName) {
                found = true;
                break;
            }
        }
        expect(found, "evaluate registered in getAvailableTools");
        expect(!ToolRegistry::isPromptAdvertised(EvaluateTool::kName),
               "evaluate not prompt-advertised");
        bool in_prompt_list = false;
        for (const ITool* t : registry.getPromptAdvertisedTools()) {
            if (t && t->name() == EvaluateTool::kName) {
                in_prompt_list = true;
                break;
            }
        }
        expect(!in_prompt_list, "evaluate absent from getPromptAdvertisedTools");
    }

    // Prompt advertising surface uses getPromptAdvertisedTools (PromptFactory::getToolList).
    {
        std::string listed;
        for (const ITool* t : registry.getPromptAdvertisedTools()) {
            listed += t->name();
            listed += "\n";
        }
        expect(listed.find("evaluate") == std::string::npos,
               "advertised tool dump excludes evaluate");
        expect(!listed.empty(), "other tools still advertised when registered");
    }

    // Arithmetic happy path.
    {
        const auto out = tool.execute(ops(nlohmann::json::array({
            {{"op", "add"}, {"args", {2, 3}}, {"id", "a"}},
            {{"op", "sub"}, {"args", {10, 4}}},
            {{"op", "mul"}, {"args", {6, 7}}},
            {{"op", "div"}, {"args", {90, 30}}, {"id", "f1"}},
        })));
        expect(out["status"] == "success", "arithmetic status success");
        expect(out["data"]["kind"] == "framework_computation", "kind framework_computation");
        expect(out["data"]["verification_scope"] == "arithmetic_comparison_boolean_only",
               "verification_scope");
        expect(out["data"].contains("disclaimer"), "disclaimer present");
        const auto& r = out["data"]["ops"];
        expect(r.size() == 4, "four arithmetic results");
        expect(r[0]["result"] == 5, "add 2+3=5");
        expect(r[0]["id"] == "a", "id echoed");
        expect(r[1]["result"] == 6, "sub 10-4=6");
        expect(r[2]["result"] == 42, "mul 6*7=42");
        expect(r[3]["result"] == 3, "div 90/30=3");
        expect(r[3].contains("result_rendered"), "numeric result_rendered");
    }

    // Comparisons and Booleans.
    {
        const auto out = tool.execute(ops(nlohmann::json::array({
            {{"op", "eq"}, {"args", {90, 90}}},
            {{"op", "ne"}, {"args", {90, 3}}},
            {{"op", "lt"}, {"args", {1, 2}}},
            {{"op", "le"}, {"args", {2, 2}}},
            {{"op", "gt"}, {"args", {3, 1}}},
            {{"op", "ge"}, {"args", {3, 3}}},
            {{"op", "and"}, {"args", {true, false}}},
            {{"op", "or"}, {"args", {false, true}}},
            {{"op", "not"}, {"args", {false}}},
        })));
        expect(out["status"] == "success", "compare/bool success");
        const auto& r = out["data"]["ops"];
        expect(r[0]["result"] == true, "eq");
        expect(r[1]["result"] == true, "ne");
        expect(r[2]["result"] == true, "lt");
        expect(r[3]["result"] == true, "le");
        expect(r[4]["result"] == true, "gt");
        expect(r[5]["result"] == true, "ge");
        expect(r[6]["result"] == false, "and");
        expect(r[7]["result"] == true, "or");
        expect(r[8]["result"] == true, "not");
    }

    // Floating-point: exact binary equality; documented precision behavior.
    {
        const double a = 0.1 + 0.2;
        const auto eq_exact = tool.execute(ops(nlohmann::json::array({
            {{"op", "eq"}, {"args", {a, 0.3}}},
        })));
        expect(eq_exact["status"] == "success", "fp eq call succeeds");
        // IEEE-754: 0.1+0.2 is typically not exactly 0.3 — assert actual binary equality.
        const bool binary_eq = (a == 0.3);
        expect(eq_exact["data"]["ops"][0]["result"] == binary_eq,
               "fp eq matches IEEE-754 binary equality (no tolerance)");

        const auto add_fp = tool.execute(ops(nlohmann::json::array({
            {{"op", "add"}, {"args", {0.1, 0.2}}},
        })));
        expect(add_fp["status"] == "success", "fp add success");
        expect(add_fp["data"]["ops"][0]["result"].get<double>() == a,
               "fp add returns IEEE-754 sum");
    }

    // Invalid operands.
    {
        const auto bad_num = tool.execute(ops(nlohmann::json::array({
            {{"op", "add"}, {"args", {"2", 3}}},
        })));
        expect(bad_num["status"] == "error", "string numeric operand errors");

        const auto bad_bool = tool.execute(ops(nlohmann::json::array({
            {{"op", "and"}, {"args", {1, true}}},
        })));
        expect(bad_bool["status"] == "error", "numeric Boolean operand errors");

        const auto nan_in = tool.execute(ops(nlohmann::json::array({
            {{"op", "add"}, {"args", {std::numeric_limits<double>::quiet_NaN(), 1.0}}},
        })));
        expect(nan_in["status"] == "error", "NaN operand errors");

        const auto arity = tool.execute(ops(nlohmann::json::array({
            {{"op", "add"}, {"args", {1}}},
        })));
        expect(arity["status"] == "error", "wrong arity errors");

        const auto unknown = tool.execute(ops(nlohmann::json::array({
            {{"op", "pow"}, {"args", {2, 3}}},
        })));
        expect(unknown["status"] == "error", "unknown op errors");
    }

    // Division by zero.
    {
        const auto out = tool.execute(ops(nlohmann::json::array({
            {{"op", "div"}, {"args", {1, 0}}},
        })));
        expect(out["status"] == "error", "div by zero errors");
        const std::string msg = out.value("error_message", "");
        expect(msg.find("division by zero") != std::string::npos, "div0 message");
    }

    // Overflow / non-finite result.
    {
        const double huge = std::numeric_limits<double>::max();
        const auto out = tool.execute(ops(nlohmann::json::array({
            {{"op", "mul"}, {"args", {huge, 2.0}}},
        })));
        expect(out["status"] == "error", "overflow mul errors");
        const std::string msg = out.value("error_message", "");
        expect(msg.find("overflow") != std::string::npos
                   || msg.find("non-finite") != std::string::npos,
               "overflow message");
    }

    // Atomic batch failure: prior ops discarded; no success payload.
    {
        const auto out = tool.execute(ops(nlohmann::json::array({
            {{"op", "add"}, {"args", {1, 1}}, {"id", "ok"}},
            {{"op", "div"}, {"args", {1, 0}}, {"id", "bad"}},
            {{"op", "add"}, {"args", {3, 3}}, {"id", "never"}},
        })));
        expect(out["status"] == "error", "atomic batch fails on second op");
        expect(!out["data"].contains("ops"), "atomic: no partial ops on error");
        const std::string msg = out.value("error_message", "");
        expect(msg.find("division by zero") != std::string::npos, "atomic reports failing op");
    }

    // Registry executeTool path.
    {
        const auto out = registry.executeTool(
            EvaluateTool::kName,
            ops(nlohmann::json::array({{{"op", "mul"}, {"args", {3, 30}}}})));
        expect(out["status"] == "success", "registry executeTool evaluate");
        expect(out["data"]["ops"][0]["result"] == 90, "3*30=90 via registry");
    }

    // Empty / oversized batches.
    {
        expect(tool.execute(ops(nlohmann::json::array())).value("status", "") == "error",
               "empty operations errors");
        nlohmann::json many = nlohmann::json::array();
        for (int i = 0; i < 33; ++i) {
            many.push_back({{"op", "add"}, {"args", {1, 1}}});
        }
        expect(tool.execute(ops(many)).value("status", "") == "error",
               "33 operations exceeds maxItems");
    }

    if (g_failures > 0) {
        std::cerr << g_failures << " failure(s)\n";
        return 1;
    }
    std::cout << "All evaluate_tool tests passed\n";
    return 0;
}
