/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — SQLiteMemoryRepository connection lifecycle
 *
 * Each repository owns one SQLite connection. Destroying the repository must
 * release that connection's memory, its file descriptors and its WAL/SHM
 * sidecars, after rolling back any open transaction. SQLite's process-wide
 * memory counter is exact only when nothing else in the process uses SQLite,
 * so this suite runs as its own single-threaded executable and checks that.
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#include "sqlite_memory_repository.h"

#include <sqlite3.h>

#include <unistd.h>

#include <cctype>
#include <chrono>
#include <climits>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
using Thoth::MemoryRepository;
using Thoth::SQLiteMemoryRepository;

constexpr int kCycles = 20;
constexpr int kMessages = 20;

sqlite3_int64 g_baseline = 0;

int64_t nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

bool fail(const std::string& message) {
    std::cerr << "FAIL: " << message << "\n";
    return false;
}

int threadCount() {
    int count = 0;
    for (const auto& entry : fs::directory_iterator("/proc/self/task")) {
        (void)entry;
        ++count;
    }
    return count;
}

// Open descriptors that refer to the database file or any of its sidecars.
int descriptorsFor(const fs::path& database) {
    const std::string base = fs::weakly_canonical(database).string();
    int count = 0;
    for (const auto& entry : fs::directory_iterator("/proc/self/fd")) {
        char target[PATH_MAX];
        const ssize_t n = readlink(entry.path().c_str(), target, sizeof(target) - 1);
        if (n <= 0) {
            continue;
        }
        target[n] = '\0';
        const std::string t(target);
        if (t == base || t == base + "-wal" || t == base + "-shm" || t == base + "-journal") {
            ++count;
        }
    }
    return count;
}

bool sidecarsAbsent(const fs::path& database) {
    for (const char* suffix : {"-wal", "-shm", "-journal"}) {
        if (fs::exists(fs::path(database.string() + suffix))) {
            return false;
        }
    }
    return true;
}

bool released(const fs::path& database, const std::string& label) {
    const sqlite3_int64 used = sqlite3_memory_used();
    if (used != g_baseline) {
        return fail(label + ": SQLite memory in use " + std::to_string(used) + " bytes, baseline "
                    + std::to_string(g_baseline));
    }
    const int fds = descriptorsFor(database);
    if (fds != 0) {
        return fail(label + ": " + std::to_string(fds) + " descriptor(s) still open on the database");
    }
    if (!sidecarsAbsent(database)) {
        return fail(label + ": WAL/SHM/journal sidecar left beside the database");
    }
    return true;
}

std::string immutableUri(const fs::path& database) {
    static const char* hex = "0123456789ABCDEF";
    std::string uri = "file:";
    for (const unsigned char c : database.string()) {
        if (std::isalnum(c) || c == '/' || c == '-' || c == '.' || c == '_' || c == '~') {
            uri += static_cast<char>(c);
        } else {
            uri += '%';
            uri += hex[c >> 4];
            uri += hex[c & 0x0F];
        }
    }
    return uri + "?immutable=1";
}

// Reads one integer from the main database file only. A plain read-only
// connection to a WAL database creates -wal/-shm and cannot remove them, so
// the verifier uses immutable=1, which never touches sidecars.
bool queryInt(const fs::path& database, const char* sql, long long& value) {
    sqlite3* db = nullptr;
    if (sqlite3_open_v2(immutableUri(database).c_str(), &db, SQLITE_OPEN_READONLY | SQLITE_OPEN_URI,
                        nullptr) != SQLITE_OK) {
        sqlite3_close(db);
        return fail("read-only open failed: " + database.string());
    }
    sqlite3_stmt* stmt = nullptr;
    bool ok = sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) == SQLITE_OK
        && sqlite3_step(stmt) == SQLITE_ROW;
    if (ok) {
        value = sqlite3_column_int64(stmt, 0);
    }
    sqlite3_finalize(stmt);
    if (sqlite3_close(db) != SQLITE_OK) {
        return fail("read-only close failed");
    }
    return ok || fail(std::string("query failed: ") + sql);
}

bool exercise(SQLiteMemoryRepository& repo, int cycle) {
    const std::string session = "lifecycle-session-" + std::to_string(cycle);
    bool ok = repo.createSession(session, nowMs());
    for (int i = 0; i < kMessages; ++i) {
        ok = ok && repo.appendMessage(session, {i % 2 ? "assistant" : "user",
                                               "message " + std::to_string(i), nowMs() + i});
    }
    ok = ok && repo.getMessages(session).size() == static_cast<std::size_t>(kMessages);
    ok = ok && repo.getHotMessageCount(session) == kMessages;
    ok = ok && repo.setMeta("lifecycle_cycle", std::to_string(cycle));
    ok = ok && repo.getMeta("lifecycle_cycle") == std::to_string(cycle);
    ok = ok && repo.storeSummary(session, "rolling", "summary");
    ok = ok && repo.getSummary(session, "rolling") == "summary";
    ok = ok && repo.upsertFact({"fact-" + std::to_string(cycle), "value", 1.0f, "lifecycle", nowMs()});
    ok = ok && !repo.searchFacts("fact").empty();
    for (int step = 0; step < 5; ++step) {
        MemoryRepository::EpisodeStepRecord record{
            "episode-" + std::to_string(cycle), "goal-" + std::to_string(cycle), step,
            "state", "action", "SUCCESS", std::vector<float>(16, 0.5f), nowMs() + step};
        ok = ok && repo.storeEpisodeStep(record);
    }
    ok = ok && repo.getAllEpisodeSteps().size() == 5;
    (void)repo.getAllTrajectories();
    (void)repo.getGraphStatistics();
    ok = ok && !repo.getAllSessionIds().empty();
    return ok;
}

bool testRepeatedLifecycle(const fs::path& root) {
    for (int cycle = 1; cycle <= kCycles; ++cycle) {
        const std::string label = "cycle " + std::to_string(cycle);
        const fs::path dir = root / ("cycle_" + std::to_string(cycle));
        fs::create_directories(dir);
        const fs::path database = dir / "memory.db";
        {
            auto repo = std::make_unique<SQLiteMemoryRepository>(database.string());
            if (!exercise(*repo, cycle)) {
                return fail(label + ": repository operations failed");
            }
            // Guards against a vacuous pass: the probes must see the open connection.
            if (sqlite3_memory_used() <= g_baseline) {
                return fail(label + ": SQLite memory accounting did not register the open connection");
            }
            if (descriptorsFor(database) == 0 || !fs::exists(fs::path(database.string() + "-wal"))) {
                return fail(label + ": descriptor or WAL probe did not see the open connection");
            }
        }
        if (!released(database, label + " after destruction")) {
            return false;
        }
        long long messages = -1;
        long long facts = -1;
        if (!queryInt(database, "SELECT count(*) FROM messages;", messages)
            || !queryInt(database, "SELECT count(*) FROM facts;", facts)) {
            return false;
        }
        if (messages != kMessages || facts != 1) {
            return fail(label + ": committed rows missing after close (messages="
                        + std::to_string(messages) + ", facts=" + std::to_string(facts) + ")");
        }
        if (!released(database, label + " after read-back")) {
            return false;
        }
    }
    return true;
}

bool testOpenTransactionRolledBackBeforeClose(const fs::path& root) {
    const fs::path dir = root / "rollback";
    fs::create_directories(dir);
    const fs::path database = dir / "memory.db";
    {
        SQLiteMemoryRepository repo(database.string());
        if (!repo.setMeta("committed", "yes") || !repo.beginTransaction()
            || !repo.setMeta("uncommitted", "yes")) {
            return fail("rollback: setup failed");
        }
    }
    if (!released(database, "rollback")) {
        return false;
    }
    long long committed = -1;
    long long uncommitted = -1;
    if (!queryInt(database, "SELECT count(*) FROM memory_meta WHERE key = 'committed';", committed)
        || !queryInt(database, "SELECT count(*) FROM memory_meta WHERE key = 'uncommitted';", uncommitted)) {
        return false;
    }
    if (committed != 1 || uncommitted != 0) {
        return fail("rollback: committed=" + std::to_string(committed)
                    + " uncommitted=" + std::to_string(uncommitted));
    }
    return released(database, "rollback after read-back");
}

bool testFailedOpenReleasesHandle(const fs::path& root) {
    const fs::path database = root / "missing_directory" / "memory.db";
    {
        SQLiteMemoryRepository repo(database.string());
        if (repo.setMeta("unexpected", "write")) {
            return fail("failed-open: write succeeded on an unopened database");
        }
    }
    if (fs::exists(database.parent_path())) {
        return fail("failed-open: database directory was created");
    }
    return released(database, "failed-open");
}

bool testUnusableDatabaseFileReleasesHandle(const fs::path& root) {
    const fs::path dir = root / "not_a_database";
    fs::create_directories(dir);
    const fs::path database = dir / "memory.db";
    {
        std::ofstream out(database, std::ios::binary);
        out << std::string(4096, 'x');
    }
    {
        SQLiteMemoryRepository repo(database.string());
        if (repo.setMeta("unexpected", "write")) {
            return fail("not-a-database: write succeeded");
        }
    }
    return released(database, "not-a-database");
}

}  // namespace

int main() {
    for (const char* name : {"THOTH_INJECT_CONSOLIDATION_FAIL", "THOTH_INJECT_RESTORE_FAIL",
                             "THOTH_INJECT_EPISODE_CHECKPOINT_FAIL", "THOTH_INJECT_CM1_CHECKPOINT_FAIL",
                             "THOTH_INJECT_CM1_WRITE_FAIL"}) {
        unsetenv(name);
    }
    if (threadCount() != 1) {
        std::cerr << "FAIL: expected a single-threaded process for exact SQLite accounting\n";
        return 1;
    }
    if (sqlite3_initialize() != SQLITE_OK) {
        std::cerr << "FAIL: sqlite3_initialize\n";
        return 1;
    }
    g_baseline = sqlite3_memory_used();

    const fs::path root = fs::temp_directory_path()
        / ("thoth-sqlite-lifecycle-" + std::to_string(getpid()));
    fs::remove_all(root);
    fs::create_directories(root);

    const bool ok = testRepeatedLifecycle(root)
        && testOpenTransactionRolledBackBeforeClose(root)
        && testFailedOpenReleasesHandle(root)
        && testUnusableDatabaseFileReleasesHandle(root);
    if (!ok) {
        std::cerr << "evidence left in " << root << "\n";
        return 1;
    }
    if (threadCount() != 1) {
        std::cerr << "FAIL: a thread appeared during the suite; accounting may be contaminated\n";
        return 1;
    }
    fs::remove_all(root);
    std::cout << "SQLite repository lifecycle tests passed (" << kCycles << " cycles)\n";
    return 0;
}
