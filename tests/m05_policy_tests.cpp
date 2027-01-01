/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — M0.5 deterministic policy enforcement
 *
 * Licensed under the MIT License (see LICENSE in the project root)
 */

#include "code_modify_tool.h"
#include "config.h"
#include "fact_store.h"
#include "fixed_evidence_containment.h"
#include "gmail_read_labels_tool.h"
#include "gmail_read_messages_tool.h"
#include "project_analyze_tool.h"
#include "project_path_sandbox.h"
#include "sqlite_memory_repository.h"
#include "store_fact_tool.h"
#include "tools.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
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

void writeFile(const fs::path& path, const std::string& content) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path);
    out << content;
}

class EnvRoot {
public:
    explicit EnvRoot(const fs::path& root) {
        const char* previous = std::getenv("THOTH_PROJECT_ROOT");
        if (previous) {
            had_previous_ = true;
            previous_ = previous;
        }
        setenv("THOTH_PROJECT_ROOT", root.c_str(), 1);
    }
    ~EnvRoot() {
        if (had_previous_) {
            setenv("THOTH_PROJECT_ROOT", previous_.c_str(), 1);
        } else {
            unsetenv("THOTH_PROJECT_ROOT");
        }
    }

private:
    bool had_previous_ = false;
    std::string previous_;
};

}  // namespace

int main() {
    const fs::path base = fs::temp_directory_path() / "thoth_m05_policy";
    fs::remove_all(base);
    const fs::path project = base / "project";
    const fs::path outside = base / "outside";
    fs::create_directories(project / "src");
    fs::create_directories(project / "nested");
    fs::create_directories(outside);
    writeFile(project / "inside.txt", "inside-ok");
    writeFile(project / "src" / "ok.h", "class InsideClass {};\n");
    writeFile(outside / "secret.txt", "OUTSIDE_SECRET");
    writeFile(outside / "leaked.h", "class LeakedClass {};\n");
    fs::create_symlink(outside / "secret.txt", project / "escape_file");
    fs::create_symlink(outside, project / "escape_dir");
    fs::create_symlink(fs::path("..") / ".." / "outside" / "secret.txt",
                       project / "nested" / "escape_rel");

    EnvRoot env(project);
    Config cfg;
    cfg.enable_tools = true;
    cfg.allow_file_io = true;
    cfg.allow_network = true;
    cfg.allow_shell_exec = false;

    {
        fs::path resolved;
        expect(Thoth::resolveInsideProjectRoot(project.string(), "inside.txt", resolved),
               "sandbox resolves a legitimate relative file");
        expect(!Thoth::resolveInsideProjectRoot(project.string(), "../outside/secret.txt", resolved),
               "sandbox rejects directory traversal");
        expect(!Thoth::resolveInsideProjectRoot(project.string(), "escape_file", resolved),
               "sandbox rejects a file symlink that leaves the project root");
        expect(!Thoth::resolveInsideProjectRoot(project.string(), "escape_dir", resolved),
               "sandbox rejects a directory symlink that leaves the project root");
        expect(!Thoth::resolveInsideProjectRoot(project.string(), "nested/escape_rel", resolved),
               "sandbox rejects a nested relative symlink escape");
        expect(!Thoth::resolveInsideProjectRoot(project.string(), (outside / "secret.txt").string(), resolved),
               "sandbox rejects an absolute path");
    }

    {
        CodeModifyTool tool(&cfg);
        const auto ok = tool.execute({{"operation", "read"}, {"file_path", "inside.txt"}});
        expect(ok.value("status", "") == "success" &&
                   ok["data"].value("content", "") == "inside-ok",
               "code_modify reads a legitimate project file");

        const auto traversal = tool.execute(
            {{"operation", "read"}, {"file_path", "../outside/secret.txt"}});
        expect(traversal.value("status", "") == "error",
               "code_modify rejects directory traversal");

        const auto symlink = tool.execute({{"operation", "read"}, {"file_path", "escape_file"}});
        expect(symlink.value("status", "") == "error",
               "code_modify rejects a symlink escape");
        expect(symlink.dump().find("OUTSIDE_SECRET") == std::string::npos,
               "code_modify symlink denial does not leak outside content");

        Config no_file;
        no_file.enable_tools = true;
        no_file.allow_file_io = false;
        no_file.allow_network = true;
        no_file.allow_shell_exec = false;
        CodeModifyTool denied_file(&no_file);
        const auto file_off = denied_file.execute(
            {{"operation", "read"}, {"file_path", "inside.txt"}});
        expect(file_off.value("status", "") == "error" &&
                   file_off.value("error_message", "").find("allow_file_io") != std::string::npos,
               "code_modify file read requires allow_file_io");

        const auto build_shell_off = denied_file.execute({{"operation", "build"}});
        expect(build_shell_off.value("status", "") == "error" &&
                   build_shell_off.value("error_message", "").find("allow_shell_exec") != std::string::npos,
               "code_modify build stays gated by allow_shell_exec when file I/O is off");

        Config shell_on;
        shell_on.enable_tools = true;
        shell_on.allow_file_io = false;
        shell_on.allow_network = true;
        shell_on.allow_shell_exec = true;
        CodeModifyTool independent(&shell_on);
        const auto read_still_denied = independent.execute(
            {{"operation", "read"}, {"file_path", "inside.txt"}});
        expect(read_still_denied.value("error_message", "").find("allow_file_io") != std::string::npos,
               "allow_shell_exec does not grant code_modify file I/O");

        CodeModifyTool missing;
        const auto no_cfg = missing.execute({{"operation", "read"}, {"file_path", "inside.txt"}});
        expect(no_cfg.value("status", "") == "error" &&
                   no_cfg.value("error_message", "").find("allow_file_io") != std::string::npos,
               "code_modify file I/O fails closed without bound config");
    }

    {
        ProjectAnalyzeTool tool(&cfg);
        const auto ok = tool.execute({{"root_path", "./"}});
        expect(ok.value("status", "") == "success", "project_analyze succeeds on the project root");
        const std::string dumped = ok.dump();
        expect(dumped.find("inside.txt") != std::string::npos,
               "project_analyze lists a legitimate project file");
        expect(dumped.find("OUTSIDE_SECRET") == std::string::npos &&
                   dumped.find("LeakedClass") == std::string::npos,
               "project_analyze does not follow symlink escapes");

        const auto escaped = tool.execute({{"root_path", "escape_dir"}});
        expect(escaped.value("status", "") == "error",
               "project_analyze rejects a root_path symlink outside the project");

        const auto traversal = tool.execute({{"root_path", "../outside"}});
        expect(traversal.value("status", "") == "error",
               "project_analyze rejects directory traversal");

        Config no_file;
        no_file.enable_tools = true;
        no_file.allow_file_io = false;
        no_file.allow_network = true;
        no_file.allow_shell_exec = false;
        ProjectAnalyzeTool denied(&no_file);
        const auto off = denied.execute({{"root_path", "./"}});
        expect(off.value("status", "") == "error" &&
                   off.value("error_message", "").find("allow_file_io") != std::string::npos,
               "project_analyze requires allow_file_io");
    }

    {
        const auto db = (base / "facts.db").string();
        Thoth::SQLiteMemoryRepository repo(db);
        Thoth::FactStore store(repo);
        StoreFactTool tool(store, &cfg);
        const auto ok = tool.execute({{"key", "m05"}, {"value", "ok"}});
        expect(ok.value("status", "") == "success", "store_fact writes when allow_file_io is true");

        Config no_file;
        no_file.enable_tools = true;
        no_file.allow_file_io = false;
        no_file.allow_network = true;
        no_file.allow_shell_exec = false;
        StoreFactTool denied(store, &no_file);
        const auto off = denied.execute({{"key", "m05b"}, {"value", "no"}});
        expect(off.value("status", "") == "error" &&
                   off.value("error_message", "").find("allow_file_io") != std::string::npos,
               "store_fact requires allow_file_io");
        expect(!store.get("m05b").has_value(), "denied store_fact does not persist");
    }

    {
        GmailReadMessagesTool tool(&cfg);
        const auto ok = tool.execute(
            {{"operation", "list"}, {"credential_id", "test-cred"}});
        expect(ok.value("status", "") == "success",
               "gmail_read_messages lists when allow_network is true");

        Config no_net;
        no_net.enable_tools = true;
        no_net.allow_file_io = true;
        no_net.allow_network = false;
        no_net.allow_shell_exec = false;
        GmailReadMessagesTool denied(&no_net);
        const auto off = denied.execute(
            {{"operation", "list"}, {"credential_id", "test-cred"}});
        expect(off.value("status", "") == "error" &&
                   off.value("error_message", "").find("allow_network") != std::string::npos,
               "gmail_read_messages requires allow_network");

        GmailReadLabelsTool labels(&no_net);
        const auto labels_off = labels.execute({{"credential_id", "test-cred"}});
        expect(labels_off.value("status", "") == "error" &&
                   labels_off.value("error_message", "").find("allow_network") != std::string::npos,
               "gmail_read_labels requires allow_network");
    }

    {
        ToolRegistry registry;
        const auto unbound = registry.executeTool(
            "summarize_text", {{"text", "hello world"}, {"num_sentences", 1}});
        expect(unbound.value("status", "") == "error" &&
                   unbound.value("error_message", "").find("enable_tools") != std::string::npos,
               "registry fails closed without bound config");

        registry.setConfig(&cfg);
        const auto allowed = registry.executeTool(
            "summarize_text", {{"text", "hello world from m05"}, {"num_sentences", 1}});
        expect(allowed.value("status", "") == "success",
               "registry executes a permitted tool when enable_tools is true");

        Config disabled;
        disabled.enable_tools = false;
        disabled.allow_file_io = true;
        disabled.allow_network = true;
        disabled.allow_shell_exec = false;
        registry.bindRuntimeConfig(&disabled);
        const auto off = registry.executeTool(
            "summarize_text", {{"text", "blocked"}, {"num_sentences", 1}});
        expect(off.value("status", "") == "error" &&
                   off.value("error_message", "").find("enable_tools") != std::string::npos,
               "registry denies execution when enable_tools is false");

        const auto grant = registry.executeTool(
            "code_modify",
            {{"operation", "read"}, {"file_path", "inside.txt"}},
            ToolExecutionGrant::Operator);
        expect(grant.value("status", "") == "error" &&
                   grant.value("error_message", "").find("enable_tools") != std::string::npos,
               "operator grant does not override enable_tools");

        registry.setConfig(&cfg);
        const auto confirm = registry.executeTool(
            "code_modify", {{"operation", "read"}, {"file_path", "inside.txt"}});
        expect(confirm.value("status", "") == "error" &&
                   confirm.value("error_message", "").find("operator confirmation") != std::string::npos,
               "code_modify still requires operator confirmation");

        const auto granted = registry.executeTool(
            "code_modify",
            {{"operation", "read"}, {"file_path", "inside.txt"}},
            ToolExecutionGrant::Operator);
        expect(granted.value("status", "") == "success" &&
                   granted["data"].value("content", "") == "inside-ok",
               "confirmed code_modify read succeeds when permissions allow");

        Thoth::FixedEvidenceContainment::enable();
        const auto contained = registry.executeTool(
            "summarize_text", {{"text", "contained"}, {"num_sentences", 1}});
        expect(contained.value("error_message", "") == "fixed_evidence_containment",
               "containment still wins over enable_tools");
    }

    fs::remove_all(base);

    if (g_failures > 0) {
        std::cerr << g_failures << " failure(s)\n";
        return 1;
    }
    std::cout << "all m0.5 policy tests passed\n";
    return 0;
}
