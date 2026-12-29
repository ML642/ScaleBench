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

HttpClient::HttpClient(const std::vector<std::string>& origins, const Traffic& traffic,
                       int concurrency) : origins_(origins), traffic_(traffic) {
    if (origins.empty() || traffic.endpoints.empty() || concurrency < 1)
        throw std::invalid_argument("Empty HTTP pool");
    static CurlRuntime runtime;
    targets_.resize(concurrency);
    for (const auto& ep : traffic_.endpoints) headers_.push_back(headers(ep));
    multi_.reset(curl_multi_init());
    if (!multi_) throw std::runtime_error("Cannot initialize HTTP pool");
    for (int i = 0; i < concurrency; ++i) {
        handles_.push_back(request());
        auto* handle = handles_.back().get();
        // One stable context per handle, even when requests finish out of order.
        if (curl_easy_setopt(handle, CURLOPT_PRIVATE, &targets_[i]))
            throw std::runtime_error("Cannot attach HTTP context");
        available_.push_back(handle);
    }
}

HttpClient::~HttpClient() {
    // Detach active requests on interruption before freeing the pool.
    for (const auto& handle : handles_) {
        curl_multi_remove_handle(multi_.get(), handle.get());
    }
}

HttpClient::Target& HttpClient::context(CURL* handle) {
    char* data = nullptr;
    if (curl_easy_getinfo(handle, CURLINFO_PRIVATE, &data) != CURLE_OK || !data)
        throw std::runtime_error("Missing HTTP target");
    return *reinterpret_cast<Target*>(data);
}

HttpClient::Headers HttpClient::headers(const Endpoint& endpoint) {
    Headers list(nullptr, curl_slist_free_all);
    for (const auto& line : endpoint.headers) {
        auto* head = curl_slist_append(list.get(), line.c_str());
        if (!head) throw std::bad_alloc();
        if (!list) list.reset(head);
    }
    return list;
}

void HttpClient::configure(CURL* handle, std::size_t replica, const Endpoint& ep, curl_slist* headers) {
    const auto url = origins_.at(replica) + ep.path;
    // Each easy handle serves different endpoints. Replace all request-specific
    // options on every use. The pool owns the immutable bodies and header lists.
    if (curl_easy_setopt(handle, CURLOPT_URL, url.c_str()) ||
        curl_easy_setopt(handle, CURLOPT_HTTPHEADER, headers) ||
        curl_easy_setopt(handle, CURLOPT_CUSTOMREQUEST, ep.method.c_str()))
        throw std::runtime_error("Cannot configure HTTP endpoint");

    if (ep.body || ep.method == "POST" || ep.method == "PUT" || ep.method == "PATCH") {
        const auto size = static_cast<curl_off_t>(ep.body ? ep.body->size() : 0);
        if (curl_easy_setopt(handle, CURLOPT_POSTFIELDSIZE_LARGE, size) ||
            curl_easy_setopt(handle, CURLOPT_POSTFIELDS, ep.body ? ep.body->c_str() : ""))
            throw std::runtime_error("Cannot configure request body");
    } else if (curl_easy_setopt(handle, CURLOPT_HTTPGET, 1L)) {
        throw std::runtime_error("Cannot clear request body");
    }
}

void HttpClient::wait_ready(const volatile std::sig_atomic_t& interrupted) {
    auto probe_headers = headers(traffic_.readiness);
    auto probe_handle = request();
    auto* probe = probe_handle.get();
    for (std::size_t replica = 0; replica < origins_.size(); ++replica) {
        configure(probe, replica, traffic_.readiness, probe_headers.get());
        auto deadline = Clock::now() + 15s;
        while (!interrupted) {
            if (curl_easy_perform(probe) == CURLE_OK && status(probe) / 100 == 2) break;
            if (Clock::now() >= deadline)
                throw std::runtime_error("Readiness GET failed for replica " +
                    std::to_string(replica) + " (HTTP " + std::to_string(status(probe)) + ")");
            std::this_thread::sleep_for(200ms);
        }
        if (interrupted) return;
    }
}

void HttpClient::send(std::size_t replica, std::size_t endpoint) {
    auto* handle = available_.back();
    configure(handle, replica, traffic_.endpoints.at(endpoint), headers_.at(endpoint).get());
    context(handle) = {replica, endpoint};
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
    const auto [replica, endpoint] = context(handle);
    checked(curl_multi_remove_handle(multi_.get(), handle));
    available_.push_back(handle);
    return HttpResult{us / 1000.0, success, replica, endpoint};
}

void HttpClient::poll(std::chrono::milliseconds timeout) {
    checked(curl_multi_poll(multi_.get(), nullptr, 0, static_cast<int>(timeout.count()), nullptr));
}

}
