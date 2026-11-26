/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — Phase 6 chat context budget regression.
 * Restores Config::chat_max_context_chars (default 16384) independent of
 * generation max_tokens / ChatPrompt::kChatMaxTokens (512). Covers config
 * round-trip, CommandProcessor::syncPromptConfig, and PromptFactory chat
 * assembly under the application budget.
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#include "chat_prompt_config.h"
#include "chat_rag_observability.h"
#include "command_processor.h"
#include "config.h"
#include "embedding_engine.h"
#include "index_manager.h"
#include "json.hpp"
#include "llm_interface.h"
#include "memory.h"
#include "prompt_factory.h"
#include "rag.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>

namespace {

namespace fs = std::filesystem;

int failures = 0;

void check(const std::string& name, bool ok) {
    if (!ok) {
        ++failures;
        std::cerr << "FAIL: " << name << "\n";
    }
}

fs::path makeTempPath(const std::string& name) {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    return fs::temp_directory_path() / (name + "_" + std::to_string(stamp));
}

struct ChatHarness {
    Config cfg;
    std::unique_ptr<Memory> memory;
    std::unique_ptr<EmbeddingEngine> engine;
    IndexManager* idx = nullptr;
    std::unique_ptr<RAGPipeline> rag;
    std::unique_ptr<LLMInterface> llm;
    std::unique_ptr<CommandProcessor> cp;

    explicit ChatHarness(const std::string& dbName) {
        cfg.database_path = makeTempPath(dbName).string();
        memory = std::make_unique<Memory>(cfg);
        engine = std::make_unique<EmbeddingEngine>(EmbeddingEngine::Method::TfIdf);
        idx = new IndexManager(engine.get());
        rag = std::make_unique<RAGPipeline>(std::move(engine), idx, &cfg, memory.get());
        llm = std::make_unique<LLMInterface>(LLMBackend::Ollama, &cfg);
        cp = std::make_unique<CommandProcessor>(*memory, *rag, *llm, &cfg);
    }

    ~ChatHarness() {
        std::error_code ec;
        fs::remove(cfg.database_path, ec);
    }
};

void testDefaultsIndependentOfGeneration() {
    Config cfg;
    check("default max_tokens is 512", cfg.max_tokens == 512);
    check("default chat_max_context_chars is 16384",
          cfg.chat_max_context_chars ==
              static_cast<int>(Thoth::ChatPrompt::kDefaultChatMaxContextChars));
    check("kDefaultChatMaxContextChars is 16384",
          Thoth::ChatPrompt::kDefaultChatMaxContextChars == 16384);
    check("kChatMaxTokens remains 512", Thoth::ChatPrompt::kChatMaxTokens == 512);

    PromptFactory::PromptConfig pcfg;
    check("PromptConfig::maxContextLength default is 16384", pcfg.maxContextLength == 16384);

    cfg.max_tokens = 128;
    check("changing max_tokens leaves chat_max_context_chars alone",
          cfg.chat_max_context_chars == 16384);
    cfg.chat_max_context_chars = 8192;
    check("changing chat_max_context_chars leaves max_tokens alone", cfg.max_tokens == 128);
}

void testConfigJsonRoundTrip() {
    const fs::path tempPath = makeTempPath("thoth_chat_ctx_cfg.json");
    Config cfg;
    cfg.max_tokens = 256;
    cfg.chat_max_context_chars = 12000;
    check("saveToJson", cfg.saveToJson(tempPath.string()));

    Config loaded;
    check("loadFromJson", loaded.loadFromJson(tempPath.string()));
    check("round-trip max_tokens", loaded.max_tokens == 256);
    check("round-trip chat_max_context_chars", loaded.chat_max_context_chars == 12000);
    check("get(chat_max_context_chars)", loaded.get("chat_max_context_chars") == "12000");

    {
        nlohmann::json j;
        j["max_tokens"] = 400;
        std::ofstream out(tempPath);
        out << j.dump(2);
    }
    Config fresh;
    check("fresh default before load without key", fresh.chat_max_context_chars == 16384);
    check("load without chat_max_context_chars key", fresh.loadFromJson(tempPath.string()));
    check("missing key keeps default 16384", fresh.chat_max_context_chars == 16384);
    check("max_tokens still loads", fresh.max_tokens == 400);

    check("Config::set chat_max_context_chars", fresh.set("chat_max_context_chars", "7777"));
    check("Config::get after set", fresh.get("chat_max_context_chars") == "7777");

    fs::remove(tempPath);
}

void testSyncPromptConfigIndependent() {
    ChatHarness h("thoth_chat_ctx_sync.db");
    h.cfg.max_tokens = 128;  // old coupling: max_tokens*4 → 512
    h.cfg.chat_max_context_chars = 16384;
    h.cp->syncPromptConfig();
    check("sync uses chat_max_context_chars not max_tokens*4",
          h.cp->promptMaxContextLengthForTest() == 16384);
    check("old coupling would have been 512",
          h.cp->promptMaxContextLengthForTest() != static_cast<size_t>(h.cfg.max_tokens * 4));

    h.cfg.max_tokens = 64;
    h.cp->syncPromptConfig();
    check("max_tokens change does not shrink chat budget",
          h.cp->promptMaxContextLengthForTest() == 16384);
    check("generation default constant still 512", Thoth::ChatPrompt::kChatMaxTokens == 512);
    check("Config::max_tokens still independent", h.cfg.max_tokens == 64);

    h.cfg.chat_max_context_chars = 4096;
    h.cp->syncPromptConfig();
    check("sync follows lowered chat_max_context_chars",
          h.cp->promptMaxContextLengthForTest() == 4096);

    h.cfg.chat_max_context_chars = 0;
    h.cp->syncPromptConfig();
    check("non-positive chat_max_context_chars falls back to 16384",
          h.cp->promptMaxContextLengthForTest() == 16384);
}

void testChatAssemblyRespectsBudget() {
    ChatHarness h("thoth_chat_ctx_assemble.db");
    PromptFactory factory(*h.memory, *h.rag);
    auto pCfg = factory.getConfig();
    pCfg.maxContextLength = 16384;
    pCfg.systemPrompt = "You are a test assistant.";
    factory.setConfig(pCfg);

    const std::string input = "What is Test Suite Expansion?";
    std::string hugeRag;
    hugeRag.reserve(40000);
    while (hugeRag.size() < 40000) {
        hugeRag +=
            "Document: completed_improvements_log.md\nLines: 1-20\n"
            "Test Suite Expansion covers regression for chat context budgets and RAG.\n---\n";
    }

    PromptFactory::ConversationBuildOptions grounded;
    grounded.grounded = true;
    Thoth::ConversationPromptMetrics metrics;
    const std::string prompt =
        factory.buildChatPrompt(input, hugeRag, false, grounded, &metrics);

    check("assembly reports final_prompt_chars", metrics.final_prompt_chars == prompt.size());
    check("complete chat prompt respects 16384 budget",
          metrics.final_prompt_chars <= 16384);
    check("oversized RAG is truncated under budget", metrics.truncated);
    check("truncation attributed to rag_context or marker",
          metrics.truncated_section == "rag_context" ||
              prompt.find("...(RAG truncated)...") != std::string::npos);
    check("RAG header present", prompt.find(Thoth::ChatPrompt::kRagContextHeader) != std::string::npos);
    check("grounding rules present", prompt.find(Thoth::ChatPrompt::kGroundingRules) != std::string::npos);
    check("anti-transcript rules present",
          prompt.find(Thoth::ChatPrompt::kAntiTranscriptRules) != std::string::npos);

    pCfg.maxContextLength = 2048;
    factory.setConfig(pCfg);
    Thoth::ConversationPromptMetrics smallMetrics;
    const std::string smallPrompt =
        factory.buildChatPrompt(input, hugeRag, false, grounded, &smallMetrics);
    check("small budget still enforced", smallMetrics.final_prompt_chars <= 2048);
    check("small budget still truncates RAG", smallMetrics.truncated);
    (void)smallPrompt;
}

void testGenerationCeilingUntouched() {
    check("kChatMaxTokens is 512", Thoth::ChatPrompt::kChatMaxTokens == 512);
    Config cfg;
    check("Config::max_tokens default is 512", cfg.max_tokens == 512);
    cfg.chat_max_context_chars = 16384;
    check("raising chat budget does not alter generation default", cfg.max_tokens == 512);
}

}  // namespace

int main() {
    testDefaultsIndependentOfGeneration();
    testConfigJsonRoundTrip();
    testSyncPromptConfigIndependent();
    testChatAssemblyRespectsBudget();
    testGenerationCeilingUntouched();

    if (failures != 0) {
        std::cerr << "chat_context_budget_tests: " << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "chat_context_budget_tests: PASS\n";
    return 0;
}
