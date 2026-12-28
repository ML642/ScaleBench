#include "HttpClient.hpp"

#include <stdexcept>
#include <thread>

namespace scalebench {
namespace {
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

struct CurlRuntime {
    CurlRuntime() {
        if (curl_global_init(CURL_GLOBAL_DEFAULT)) throw std::runtime_error("curl init failed");
    }
    ~CurlRuntime() { curl_global_cleanup(); }
};

size_t discard(char*, size_t size, size_t count, void*) { return size * count; }

using Request = std::unique_ptr<CURL, decltype(&curl_easy_cleanup)>;
Request request() {
    Request handle(curl_easy_init(), curl_easy_cleanup);
    if (!handle ||
        curl_easy_setopt(handle.get(), CURLOPT_PROXY, "") ||
        curl_easy_setopt(handle.get(), CURLOPT_TIMEOUT_MS, 2000L) ||
        curl_easy_setopt(handle.get(), CURLOPT_WRITEFUNCTION, discard))
        throw std::runtime_error("Cannot configure HTTP request");
    return handle;
}

long status(CURL* handle) {
    long code = 0;
    curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &code);
    return code;
}

void checked(CURLMcode code) {
    if (code != CURLM_OK) throw std::runtime_error(curl_multi_strerror(code));
}

}

HttpClient::HttpClient(const std::vector<std::string>& urls, int concurrency) {
    if (urls.empty() || concurrency < 1) throw std::invalid_argument("Empty HTTP pool");
    for (const auto& url : urls) targets_.push_back({url, targets_.size()});
    static CurlRuntime runtime;
    multi_.reset(curl_multi_init());
    if (!multi_) throw std::runtime_error("Cannot initialize HTTP pool");
    for (int i = 0; i < concurrency; ++i) {
        handles_.push_back(request());
        available_.push_back(handles_.back().get());
    }
}

HttpClient::~HttpClient() {
    // Detach active requests on interruption before freeing the pool.
    for (const auto& handle : handles_) {
        curl_multi_remove_handle(multi_.get(), handle.get());
    }
}

void HttpClient::target(CURL* handle, std::size_t replica) {
    auto& target = targets_.at(replica);
    // Targets stay at stable addresses until all easy handles are destroyed.
    if (curl_easy_setopt(handle, CURLOPT_URL, target.url.c_str()) ||
        curl_easy_setopt(handle, CURLOPT_PRIVATE, &target))
        throw std::runtime_error("Cannot select HTTP target");
}

void HttpClient::wait_ready(const volatile std::sig_atomic_t& interrupted) {
    auto* probe = available_.at(0);
    for (const auto& endpoint : targets_) {
        target(probe, endpoint.index);
        auto deadline = Clock::now() + 15s;
        while (!interrupted) {
            if (curl_easy_perform(probe) == CURLE_OK && status(probe) / 100 == 2) break;
            if (Clock::now() >= deadline)
                throw std::runtime_error("Readiness GET failed for replica " +
                    std::to_string(endpoint.index) + " (HTTP " + std::to_string(status(probe)) + ")");
            std::this_thread::sleep_for(200ms);
        }
        if (interrupted) return;
    }
}

void HttpClient::send(std::size_t replica) {
    target(available_.back(), replica);
    checked(curl_multi_add_handle(multi_.get(), available_.back()));
    available_.pop_back();
}

void HttpClient::perform() {
    int running = 0;
    checked(curl_multi_perform(multi_.get(), &running));
}

std::optional<HttpResult> HttpClient::next_result() {
    int pending = 0;
    auto* message = curl_multi_info_read(multi_.get(), &pending);
    if (!message) return std::nullopt;

    auto* handle = message->easy_handle;
    bool success = message->data.result == CURLE_OK && status(handle) / 100 == 2;
    curl_off_t us = 0;
    curl_easy_getinfo(handle, CURLINFO_TOTAL_TIME_T, &us);
    char* data = nullptr;
    if (curl_easy_getinfo(handle, CURLINFO_PRIVATE, &data) != CURLE_OK || !data)
        throw std::runtime_error("Missing HTTP target");
    const auto replica = reinterpret_cast<const Target*>(data)->index;
    checked(curl_multi_remove_handle(multi_.get(), handle));
    available_.push_back(handle);
    return HttpResult{us / 1000.0, success, replica};
}

void HttpClient::poll(std::chrono::milliseconds timeout) {
    checked(curl_multi_poll(multi_.get(), nullptr, 0, static_cast<int>(timeout.count()), nullptr));
}

}
