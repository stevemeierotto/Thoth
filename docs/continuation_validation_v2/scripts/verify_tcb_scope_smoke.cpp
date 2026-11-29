/*
 * CV v2 harness smoke — session bind admission + isolation (read-only vs Engine policy).
 * Links existing libbasic_agent; does not change Engine source.
 *
 * Build (from repo root, after debug build):
 *   g++ -std=c++17 -O0 -g \
 *     -I external/basic_agent/include -I external/basic_agent/third_party \
 *     docs/continuation_validation_v2/scripts/verify_tcb_scope_smoke.cpp \
 *     -L build/debug/external/basic_agent -Wl,-rpath,build/debug/external/basic_agent \
 *     -lbasic_agent -pthread -o /tmp/cv_v2_tcb_scope_smoke
 */
#include "agent_context_retrieval.h"
#include "config.h"
#include "embedding_engine.h"
#include "file_handler.h"
#include "index_manager.h"

#include <filesystem>
#include <iostream>
#include <string>

namespace fs = std::filesystem;

int main() {
    Config cfg;
    auto engine = std::make_unique<EmbeddingEngine>(EmbeddingEngine::Method::TfIdf, &cfg);
    IndexManager idx(engine.get());

    FileHandler fh;
    const fs::path rag_dir = fs::path(fh.getAgentWorkspacePath()) / "rag" / "cv_v2_smoke";
    fs::create_directories(rag_dir);

    const std::string session_a = "cv-v2-smoke-A";
    const std::string session_b = "cv-v2-smoke-B";
    const std::string body = "Helios Relay Protocol v3 carrier frequency 915.0 MHz CV_V2_GOLD_TOKEN";

    const fs::path doc = rag_dir / "helios_smoke.txt";
    if (fs::exists(doc)) {
        fs::remove(doc);
    }

    const auto outcome =
        idx.createCorpusDocument(rag_dir.string(), "helios_smoke.txt", body, session_a);
    if (!outcome.ok) {
        std::cerr << "createCorpusDocument failed: " << outcome.error << "\n";
        return 1;
    }
    idx.indexFile(doc.string());

    Thoth::RetrievalScope scopeA = Thoth::resolveAgentContextRetrievalScope(session_a, &idx);
    const auto hitsA = idx.retrieveChunks("Helios Relay Protocol carrier 915", 8, &scopeA);
    if (hitsA.empty()) {
        std::cerr << "FAIL: bound session A should retrieve attachment\n";
        return 2;
    }

    bool gold = false;
    bool tier_ok = false;
    for (const auto& c : idx.getChunks()) {
        if (c.corpus_tier == "session_attachment" && c.owner_context_id == session_a) {
            tier_ok = true;
        }
        if (c.code.find("CV_V2_GOLD_TOKEN") != std::string::npos
            || c.code.find("915.0") != std::string::npos) {
            gold = true;
        }
    }
    if (!tier_ok || !gold) {
        std::cerr << "FAIL: expected session_attachment owner + gold text in index\n";
        return 3;
    }

    Thoth::RetrievalScope scopeB = Thoth::resolveAgentContextRetrievalScope(session_b, &idx);
    const auto hitsB = idx.retrieveChunks("Helios Relay Protocol carrier 915", 8, &scopeB);
    if (!hitsB.empty()) {
        std::cerr << "FAIL: session B must not see session A attachment\n";
        return 4;
    }

    // Unbound orphan must not enter default scope
    const fs::path orphan = rag_dir / "orphan_smoke.txt";
    if (fs::exists(orphan)) {
        fs::remove(orphan);
    }
    const auto orphan_out =
        idx.createCorpusDocument(rag_dir.string(), "orphan_smoke.txt", "ORPHAN_ONLY_TOKEN", "");
    if (!orphan_out.ok) {
        std::cerr << "orphan create failed: " << orphan_out.error << "\n";
        return 5;
    }
    idx.indexFile(orphan.string());
    Thoth::RetrievalScope scopeAny = Thoth::resolveAgentContextRetrievalScope("any-session", &idx);
    const auto hitsOrphan = idx.retrieveChunks("ORPHAN_ONLY_TOKEN", 8, &scopeAny);
    if (!hitsOrphan.empty()) {
        std::cerr << "FAIL: unbound orphan must not enter default Agent Context\n";
        return 6;
    }

    // Production scope must not list legacy_orphan
    Thoth::RetrievalScope production = Thoth::resolveAgentContextRetrievalScope("x", nullptr);
    for (const auto& t : production.allowed_tiers) {
        if (t == "legacy_orphan") {
            std::cerr << "FAIL: production scope must not allow legacy_orphan\n";
            return 7;
        }
    }

    fs::remove(doc);
    fs::remove(orphan);
    std::cout << "PASS cv_v2_tcb_scope_smoke\n";
    return 0;
}
