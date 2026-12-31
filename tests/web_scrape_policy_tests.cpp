/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — M0.4 web_scrape network-boundary tests
 *
 * Licensed under the MIT License (see LICENSE in the project root)
 */

#include "config.h"
#include "tools.h"
#include "web_scrape_policy.h"
#include "web_scrape_tool.h"

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <map>
#include <string>
#include <vector>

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

struct FixtureState {
    std::map<std::string, std::vector<std::string>> dns;
    std::map<std::string, Thoth::WebScrape::HttpResponse> http;
    std::vector<Thoth::WebScrape::HttpRequest> requests;
    std::chrono::steady_clock::time_point now{std::chrono::steady_clock::now()};
    int dns_advance_ms = 0;
    int http_advance_ms = 0;
};

void installFixtures(FixtureState& state) {
    Thoth::WebScrape::setTestHooks(
        [&state](const std::string& host, int, int timeout_ms) {
            Thoth::WebScrape::DnsResult result;
            if (timeout_ms <= 0) {
                result.error = "web_scrape deadline exceeded";
                return result;
            }
            state.now += std::chrono::milliseconds(state.dns_advance_ms);
            const auto it = state.dns.find(host);
            if (it == state.dns.end()) {
                result.error = "fixture DNS miss";
                return result;
            }
            result.ok = true;
            result.addresses = it->second;
            return result;
        },
        [&state](const Thoth::WebScrape::HttpRequest& request) {
            state.requests.push_back(request);
            state.now += std::chrono::milliseconds(state.http_advance_ms);
            Thoth::WebScrape::HttpResponse response;
            if (request.timeout_ms <= 0) {
                response.timed_out = true;
                response.error = "web_scrape deadline exceeded";
                return response;
            }
            const auto it = state.http.find(request.url);
            if (it == state.http.end()) {
                response.error = "fixture HTTP miss";
                return response;
            }
            response = it->second;
            if (response.body.size() > request.max_body_bytes) {
                response.ok = false;
                response.body_too_large = true;
                response.error = "Response body exceeds size limit";
            }
            return response;
        },
        [&state]() { return state.now; });
}

nlohmann::json scrape(WebScrapeTool& tool, const std::string& url) {
    return tool.execute({{"url", url}});
}

Thoth::WebScrape::HttpResponse okHtml(const std::string& body) {
    Thoth::WebScrape::HttpResponse response;
    response.ok = true;
    response.status = 200;
    response.body = body;
    return response;
}

Thoth::WebScrape::HttpResponse redirectTo(const std::string& location) {
    Thoth::WebScrape::HttpResponse response;
    response.ok = true;
    response.status = 302;
    response.location = location;
    return response;
}

}  // namespace

int main() {
    unsetenv("THOTH_MOCK_SCRAPE");

    expect(Thoth::WebScrape::isPublicIpAddress("8.8.8.8"), "public IPv4 is allowed");
    expect(!Thoth::WebScrape::isPublicIpAddress("127.0.0.1"), "loopback IPv4 is denied");
    expect(!Thoth::WebScrape::isPublicIpAddress("10.0.0.1"), "RFC1918 IPv4 is denied");
    expect(!Thoth::WebScrape::isPublicIpAddress("169.254.169.254"), "link-local IPv4 is denied");
    expect(!Thoth::WebScrape::isPublicIpAddress("::1"), "loopback IPv6 is denied");
    expect(!Thoth::WebScrape::isPublicIpAddress("::ffff:127.0.0.1"),
           "IPv4-mapped loopback is denied");
    expect(!Thoth::WebScrape::isPublicIpAddress("::ffff:10.1.2.3"),
           "IPv4-mapped RFC1918 is denied");
    expect(Thoth::WebScrape::isPublicIpAddress("::ffff:8.8.8.8"),
           "IPv4-mapped public IPv4 is allowed");

    {
        std::string error;
        expect(!Thoth::WebScrape::addressesArePublic({"8.8.8.8", "192.168.1.10"}, error),
               "mixed public/private DNS results are denied");
        expect(Thoth::WebScrape::addressesArePublic({"8.8.8.8", "1.1.1.1"}, error),
               "all-public DNS results are allowed");
    }

    {
        std::string buffer;
        expect(Thoth::WebScrape::appendCappedBody(buffer, "abcd", 4, 4),
               "body at the cap is accepted");
        expect(!Thoth::WebScrape::appendCappedBody(buffer, "e", 1, 4),
               "body over the cap is rejected");
    }

    Config cfg;
    WebScrapeTool tool(&cfg);
    expect(!tool.requires_confirmation(), "web_scrape confirmation stays off");

    {
        WebScrapeTool unbound;
        const auto denied = scrape(unbound, "https://public.example/");
        expect(denied.value("status", "") == "error", "missing config fails closed");
    }

    {
        Config denied_web;
        denied_web.allow_web = false;
        WebScrapeTool denied_tool(&denied_web);
        const auto denied = scrape(denied_tool, "https://public.example/");
        expect(denied.value("status", "") == "error" &&
                   denied.value("error_message", "").find("allow_web") != std::string::npos,
               "allow_web false fails closed");
    }

    {
        Config denied_net;
        denied_net.allow_network = false;
        WebScrapeTool denied_tool(&denied_net);
        const auto denied = scrape(denied_tool, "https://public.example/");
        expect(denied.value("status", "") == "error", "allow_network false fails closed");
    }

    FixtureState state;
    state.dns["public.example"] = {"8.8.8.8"};
    state.dns["mixed.example"] = {"8.8.8.8", "10.0.0.8"};
    state.dns["mapped.example"] = {"::ffff:127.0.0.1"};
    state.dns["next.example"] = {"1.1.1.1"};
    state.http["https://public.example/"] = okHtml("<html>Hello scrape</html>");
    state.http["https://public.example/start"] = redirectTo("https://next.example/final");
    state.http["https://next.example/final"] = okHtml("<p>redirected</p>");
    state.http["https://public.example/to-private"] = redirectTo("http://127.0.0.1/secret");
    state.http["https://public.example/loop"] = redirectTo("https://public.example/loop");
    state.http["https://public.example/big"] = okHtml(std::string(Thoth::WebScrape::kMaxBodyBytes + 1, 'a'));
    installFixtures(state);

    {
        const auto file_denied = scrape(tool, "file:///etc/passwd");
        expect(file_denied.value("status", "") == "error", "file scheme is denied");
        const auto ftp_denied = scrape(tool, "ftp://public.example/file");
        expect(ftp_denied.value("status", "") == "error", "ftp scheme is denied");
        const auto userinfo = scrape(tool, "https://user:pass@public.example/");
        expect(userinfo.value("status", "") == "error", "URL userinfo is denied");
        const auto local = scrape(tool, "http://localhost/");
        expect(local.value("status", "") == "error", "localhost is denied");
        const auto loopback = scrape(tool, "http://127.0.0.1/");
        expect(loopback.value("status", "") == "error", "loopback literal is denied");
        const auto mapped = scrape(tool, "http://[::ffff:127.0.0.1]/");
        expect(mapped.value("status", "") == "error", "IPv4-mapped loopback literal is denied");
    }

    {
        const auto mixed = scrape(tool, "https://mixed.example/");
        expect(mixed.value("status", "") == "error",
               "hostname with mixed public/private answers is denied");
        const auto mapped_dns = scrape(tool, "https://mapped.example/");
        expect(mapped_dns.value("status", "") == "error",
               "hostname resolving to IPv4-mapped loopback is denied");
    }

    {
        state.requests.clear();
        setenv("HTTP_PROXY", "http://127.0.0.1:9", 1);
        setenv("http_proxy", "http://127.0.0.1:9", 1);
        setenv("HTTPS_PROXY", "http://127.0.0.1:9", 1);
        setenv("ALL_PROXY", "http://127.0.0.1:9", 1);
        const auto ok = scrape(tool, "https://public.example/");
        unsetenv("HTTP_PROXY");
        unsetenv("http_proxy");
        unsetenv("HTTPS_PROXY");
        unsetenv("ALL_PROXY");
        expect(ok.value("status", "") == "success", "public fixture fetch succeeds");
        expect(ok["data"].value("content", "").find("Hello scrape") != std::string::npos,
               "public fixture body is cleaned");
        expect(!state.requests.empty() && state.requests.back().disable_proxy,
               "fetch disables environment proxies");
        expect(!state.requests.empty() &&
                   state.requests.back().pinned_addresses == std::vector<std::string>{"8.8.8.8"},
               "fetch pins the validated public address");
        expect(!state.requests.empty() && state.requests.back().timeout_ms > 0 &&
                   state.requests.back().timeout_ms <= Thoth::WebScrape::kOperationDeadlineMs,
               "fetch uses the remaining operation deadline");
        expect(!state.requests.empty() &&
                   state.requests.back().connect_timeout_ms <= Thoth::WebScrape::kConnectTimeoutMs,
               "connect timeout stays within the bound");
    }

    {
        const auto redirected = scrape(tool, "https://public.example/start");
        expect(redirected.value("status", "") == "success",
               "public redirect is followed after revalidation");
        const auto private_redirect = scrape(tool, "https://public.example/to-private");
        expect(private_redirect.value("status", "") == "error",
               "redirect to a loopback destination is denied");
        const auto too_many = scrape(tool, "https://public.example/loop");
        expect(too_many.value("status", "") == "error", "redirect limit is enforced");
        const auto big = scrape(tool, "https://public.example/big");
        expect(big.value("status", "") == "error", "oversized fixture body is denied");
    }

    {
        setenv("THOTH_MOCK_SCRAPE", "true", 1);
        const auto mock_private = scrape(tool, "http://127.0.0.1/");
        expect(mock_private.value("status", "") == "error",
               "mock scrape still applies destination policy");
        const auto mock_public = scrape(tool, "https://public.example/");
        expect(mock_public.value("status", "") == "success",
               "mock scrape succeeds after public policy checks");
        unsetenv("THOTH_MOCK_SCRAPE");
    }

    {
        FixtureState deadline;
        deadline.dns["slow.example"] = {"8.8.8.8"};
        deadline.http["https://slow.example/"] = redirectTo("https://slow.example/next");
        deadline.http["https://slow.example/next"] = okHtml("late");
        deadline.dns_advance_ms = 4000;
        deadline.http_advance_ms = 7000;
        installFixtures(deadline);
        const auto timed = scrape(tool, "https://slow.example/");
        expect(timed.value("status", "") == "error" &&
                   timed.value("error_message", "").find("deadline") != std::string::npos,
               "single 10s deadline covers DNS, fetch, and redirects");
    }

    {
        ToolRegistry registry;
        registry.setConfig(&cfg);
        FixtureState registry_state;
        registry_state.dns["public.example"] = {"8.8.8.8"};
        registry_state.http["https://public.example/"] = okHtml("registry");
        installFixtures(registry_state);
        const auto allowed = registry.executeTool("web_scrape", {{"url", "https://public.example/"}});
        expect(allowed.value("status", "") == "success",
               "registry setConfig binds web_scrape flags");
        Config no_web;
        no_web.allow_web = false;
        registry.setConfig(&no_web);
        const auto denied = registry.executeTool("web_scrape", {{"url", "https://public.example/"}});
        expect(denied.value("status", "") == "error",
               "registry allow_web false denies web_scrape");
    }

    Thoth::WebScrape::clearTestHooks();

    if (g_failures != 0) {
        std::cerr << g_failures << " web_scrape policy tests failed\n";
        return 1;
    }
    std::cout << "web_scrape policy tests passed\n";
    return 0;
}
