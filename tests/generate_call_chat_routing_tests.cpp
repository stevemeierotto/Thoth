/*
 * Copyright (c) 2025 Steve Meierotto
 *
 * Dedicated generateCall chat-routing / payload regression tests.
 * Uses a recording InferenceClient — not MockInferenceClient's generate bridge.
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#include "chat_prompt_config.h"
#include "config.h"
#include "generation_call.h"
#include "inference_client.h"
#include "llama_server_client.h"
#include "llm_interface.h"

#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include <json.hpp>

namespace {

class EnvOverride {
public:
    EnvOverride(const char* key, const char* value) : key_(key) {
        const char* prev = std::getenv(key);
        if (prev) {
            had_prev_ = true;
            prev_ = prev;
        }
        if (value) {
            setenv(key, value, 1);
        } else {
            unsetenv(key);
        }
    }
    ~EnvOverride() {
        if (had_prev_) {
            setenv(key_.c_str(), prev_.c_str(), 1);
        } else {
            unsetenv(key_.c_str());
        }
    }
    EnvOverride(const EnvOverride&) = delete;
    EnvOverride& operator=(const EnvOverride&) = delete;

private:
    std::string key_;
    bool had_prev_ = false;
    std::string prev_;
};

/** Records generate vs generateChat; does not bridge chat→generate. */
class RoutingProbeClient final : public Thoth::InferenceClient {
public:
    std::string backend_name = "llama_cpp";
    bool fail_chat = false;
    int generate_calls = 0;
    int chat_calls = 0;
    Thoth::InferenceGenerateRequest last_generate;
    Thoth::InferenceChatRequest last_chat;

    Thoth::InferenceGenerateResult generate(const Thoth::InferenceGenerateRequest& request) override {
        ++generate_calls;
        last_generate = request;
        Thoth::InferenceGenerateResult result;
        result.ok = true;
        result.text = "completions-path";
        result.finish_reason = "stop";
        result.provider_usage_reported = true;
        result.token_usage.prompt_tokens = 3;
        result.token_usage.completion_tokens = 2;
        result.token_usage.total_tokens = 5;
        return result;
    }

    Thoth::InferenceGenerateResult generateChat(const Thoth::InferenceChatRequest& request) override {
        ++chat_calls;
        last_chat = request;
        Thoth::InferenceGenerateResult result;
        if (fail_chat) {
            result.ok = false;
            result.error = "probe chat failure (no completions retry)";
            return result;
        }
        result.ok = true;
        result.text = "chat-path";
        result.finish_reason = "stop";
        result.provider_usage_reported = true;
        result.token_usage.prompt_tokens = 4;
        result.token_usage.completion_tokens = 2;
        result.token_usage.total_tokens = 6;
        return result;
    }

    Thoth::InferenceEmbedResult embed(const Thoth::InferenceEmbedRequest&) override {
        Thoth::InferenceEmbedResult result;
        result.ok = false;
        result.error = "RoutingProbeClient does not embed";
        return result;
    }

    Thoth::InferenceHealthResult health() override {
        Thoth::InferenceHealthResult result;
        result.reachable = true;
        return result;
    }

    std::string backendName() const override { return backend_name; }
};

bool expect(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        return false;
    }
    return true;
}

bool testDefaultRoutesToUserOnlyChat() {
    EnvOverride mode("THOTH_GENERATE_CALL_INFERENCE_MODE", nullptr);
    EnvOverride backend("THOTH_INFERENCE_BACKEND", "llama_cpp");

    Config cfg;
    cfg.llm_model = "probe-model";
    cfg.temperature = 0.7;
    cfg.top_p = 1.0;
    cfg.max_tokens = 512;

    auto probe = std::make_unique<RoutingProbeClient>();
    auto* raw = probe.get();
    LLMInterface llm(LLMBackend::Ollama, &cfg);
    llm.setInferenceClientForTests(std::move(probe));

    const std::string prompt = "EXACT_PROMPT_BODY\n{\"key\":1}";
    Thoth::GenerationCallContext ctx;
    ctx.call_type = "probe";
    const auto outcome = llm.generateCall(prompt, -1, {}, ctx);

    if (!expect(outcome.ok, "default chat path ok") ||
        !expect(outcome.text == "chat-path", "default text from chat") ||
        !expect(raw->chat_calls == 1, "generateChat called once") ||
        !expect(raw->generate_calls == 0, "generate must not be called") ||
        !expect(raw->last_chat.messages.size() == 1, "single message") ||
        !expect(raw->last_chat.messages[0].role == "user", "user-only role") ||
        !expect(raw->last_chat.messages[0].content == prompt, "prompt unchanged") ||
        !expect(raw->last_chat.stop_sequences.empty(), "no default stops") ||
        !expect(raw->last_chat.max_tokens == 512, "max_tokens from config") ||
        !expect(raw->last_chat.temperature == 0.7, "temperature from config")) {
        return false;
    }
    return true;
}

bool testCompletionsRollbackEnv() {
    EnvOverride mode("THOTH_GENERATE_CALL_INFERENCE_MODE", "completions");
    EnvOverride backend("THOTH_INFERENCE_BACKEND", "llama_cpp");

    Config cfg;
    cfg.llm_model = "probe-model";
    cfg.max_tokens = 256;

    auto probe = std::make_unique<RoutingProbeClient>();
    auto* raw = probe.get();
    LLMInterface llm(LLMBackend::Ollama, &cfg);
    llm.setInferenceClientForTests(std::move(probe));

    const auto outcome = llm.generateCall("rollback-prompt", 128, {"\\nStop."}, {});
    if (!expect(outcome.ok, "completions rollback ok") ||
        !expect(outcome.text == "completions-path", "completions text") ||
        !expect(raw->generate_calls == 1, "generate called") ||
        !expect(raw->chat_calls == 0, "chat must not be called") ||
        !expect(raw->last_generate.prompt == "rollback-prompt", "raw prompt") ||
        !expect(raw->last_generate.stop_sequences.size() == 1, "caller stops preserved") ||
        !expect(raw->last_generate.max_tokens == 128, "num_predict override")) {
        return false;
    }
    return true;
}

bool testOllamaBackendSelectedBeforeInference() {
    EnvOverride mode("THOTH_GENERATE_CALL_INFERENCE_MODE", nullptr);
    EnvOverride backend("THOTH_INFERENCE_BACKEND", "llama_cpp");

    Config cfg;
    cfg.llm_model = "probe-model";
    cfg.max_tokens = 64;

    auto probe = std::make_unique<RoutingProbeClient>();
    probe->backend_name = "ollama";
    auto* raw = probe.get();
    LLMInterface llm(LLMBackend::Ollama, &cfg);
    llm.setInferenceClientForTests(std::move(probe));

    const auto outcome = llm.generateCall("ollama-prompt", -1, {}, {});
    if (!expect(outcome.ok, "ollama preselect ok") ||
        !expect(raw->generate_calls == 1, "ollama uses generate") ||
        !expect(raw->chat_calls == 0, "ollama must not call generateChat") ||
        !expect(raw->last_generate.prompt == "ollama-prompt", "ollama prompt")) {
        return false;
    }
    return true;
}

bool testFailedChatDoesNotRetryCompletions() {
    EnvOverride mode("THOTH_GENERATE_CALL_INFERENCE_MODE", nullptr);
    EnvOverride backend("THOTH_INFERENCE_BACKEND", "llama_cpp");

    Config cfg;
    cfg.llm_model = "probe-model";

    auto probe = std::make_unique<RoutingProbeClient>();
    probe->fail_chat = true;
    auto* raw = probe.get();
    LLMInterface llm(LLMBackend::Ollama, &cfg);
    llm.setInferenceClientForTests(std::move(probe));

    const auto outcome = llm.generateCall("will-fail-chat", -1, {}, {});
    if (!expect(!outcome.ok, "chat failure surfaces") ||
        !expect(raw->chat_calls == 1, "chat attempted once") ||
        !expect(raw->generate_calls == 0, "no completions retry after chat failure") ||
        !expect(outcome.error.find("no completions retry") != std::string::npos,
                "original chat error preserved")) {
        return false;
    }
    return true;
}

bool testCallerTempTimeoutStopsOnChatPath() {
    EnvOverride mode("THOTH_GENERATE_CALL_INFERENCE_MODE", nullptr);
    EnvOverride backend("THOTH_INFERENCE_BACKEND", "llama_cpp");
    EnvOverride shared_timeout("THOTH_LLM_TIMEOUT_SECONDS", "900");

    Config cfg;
    cfg.llm_model = "probe-model";
    cfg.temperature = 0.7;
    cfg.max_tokens = 512;

    auto probe = std::make_unique<RoutingProbeClient>();
    auto* raw = probe.get();
    LLMInterface llm(LLMBackend::Ollama, &cfg);
    llm.setInferenceClientForTests(std::move(probe));

    const std::vector<std::string> stops = {"\\nStop."};
    const auto outcome =
        llm.generateCall("cm1-like", 256, stops, {}, /*temperature=*/0.0, /*timeout=*/17L);

    if (!expect(outcome.ok, "override chat ok") ||
        !expect(raw->chat_calls == 1, "chat called") ||
        !expect(raw->generate_calls == 0, "no generate") ||
        !expect(raw->last_chat.temperature == 0.0, "temperature override") ||
        !expect(raw->last_chat.max_tokens == 256, "max tokens override") ||
        !expect(raw->last_chat.stop_sequences == stops, "caller stops only") ||
        !expect(raw->last_chat.timeout_seconds.has_value(), "timeout set") ||
        !expect(*raw->last_chat.timeout_seconds == 17L, "timeout value")) {
        return false;
    }
    return true;
}

bool testUserOnlyChatPayloadSerialization() {
    Thoth::InferenceChatRequest request;
    request.model = "chat";
    request.max_tokens = 512;
    request.temperature = 0.7;
    request.top_p = 1.0;
    request.messages.push_back({"user", "FROZEN_STAGE2_PROMPT"});

    const auto payload =
        nlohmann::json::parse(Thoth::LlamaServerClient::serializeChatPayload(request));
    if (!expect(payload.contains("messages"), "messages present") ||
        !expect(!payload.contains("prompt"), "no prompt field") ||
        !expect(payload["messages"].size() == 1, "one message") ||
        !expect(payload["messages"][0]["role"] == "user", "user role") ||
        !expect(payload["messages"][0]["content"] == "FROZEN_STAGE2_PROMPT", "content") ||
        !expect(!payload.contains("stop"), "empty stops omitted") ||
        !expect(payload["max_tokens"] == 512, "max_tokens") ||
        !expect(payload["stream"] == false, "stream false")) {
        return false;
    }
    return true;
}

bool testGenerateCallModeEnvHelper() {
    {
        EnvOverride mode("THOTH_GENERATE_CALL_INFERENCE_MODE", nullptr);
        if (!expect(Thoth::ChatPrompt::generateCallInferenceModeFromEnv() ==
                        Thoth::ChatPrompt::GenerateCallInferenceMode::Chat,
                    "default chat mode")) {
            return false;
        }
    }
    {
        EnvOverride mode("THOTH_GENERATE_CALL_INFERENCE_MODE", "completions");
        if (!expect(Thoth::ChatPrompt::generateCallInferenceModeFromEnv() ==
                        Thoth::ChatPrompt::GenerateCallInferenceMode::Completions,
                    "completions mode")) {
            return false;
        }
    }
    return true;
}

} // namespace

int main() {
    int failures = 0;
    const struct {
        const char* name;
        bool (*fn)();
    } tests[] = {
        {"testGenerateCallModeEnvHelper", testGenerateCallModeEnvHelper},
        {"testUserOnlyChatPayloadSerialization", testUserOnlyChatPayloadSerialization},
        {"testDefaultRoutesToUserOnlyChat", testDefaultRoutesToUserOnlyChat},
        {"testCompletionsRollbackEnv", testCompletionsRollbackEnv},
        {"testOllamaBackendSelectedBeforeInference", testOllamaBackendSelectedBeforeInference},
        {"testFailedChatDoesNotRetryCompletions", testFailedChatDoesNotRetryCompletions},
        {"testCallerTempTimeoutStopsOnChatPath", testCallerTempTimeoutStopsOnChatPath},
    };
    for (const auto& t : tests) {
        std::cout << "RUN " << t.name << "\n";
        if (!t.fn()) {
            ++failures;
        } else {
            std::cout << "  ok\n";
        }
    }
    if (failures != 0) {
        std::cerr << failures << " test(s) failed\n";
        return 1;
    }
    std::cout << "All generateCall chat routing tests passed\n";
    return 0;
}
