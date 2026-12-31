#pragma once

#include "Target.hpp"
#include "Workload/TrafficPlan.hpp"
#include <curl/curl.h>
#include <chrono>
#include <csignal>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace scalebench {

struct HttpResult {
    double milliseconds;
    bool success;
    std::size_t replica;
    std::size_t endpoint;
    std::size_t stage;
};

class HttpClient {
public:
    HttpClient(const std::vector<HttpTarget>& origins, const Traffic& traffic,
               int concurrency);
    ~HttpClient();
    void wait_ready(std::size_t replica, const Endpoint& probe, const std::string& name,
                    const volatile std::sig_atomic_t& interrupted, int timeout);
    static bool probe_get(const std::string& origin, const std::string& path, std::string* document = nullptr);
    static std::string discover_path(const std::string& origin, const std::string& name,
                                     const volatile std::sig_atomic_t& interrupted, int timeout);
    bool available() const { return !available_.empty(); }
    bool busy() const { return available_.size() != handles_.size(); }
    void send(std::size_t replica, const ScheduledRequest& scheduled);
    void perform();
    std::optional<HttpResult> next_result();
    void poll(std::chrono::milliseconds timeout);

private:
    using Request = std::unique_ptr<CURL, decltype(&curl_easy_cleanup)>;
    struct Target {
        std::size_t replica;
        std::size_t endpoint;
        std::size_t stage;
    };
    static Target& context(CURL* handle);
    using Headers = std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)>;
    static Headers headers(const Endpoint& endpoint);
    void configure(CURL* handle, std::size_t replica, const Endpoint& endpoint, curl_slist* headers);
    std::vector<HttpTarget> origins_;
    Traffic traffic_;
    std::vector<Headers> headers_;
    std::vector<Target> targets_;
    std::vector<Request> handles_;
    std::vector<CURL*> available_;
    std::unique_ptr<CURLM, decltype(&curl_multi_cleanup)> multi_{nullptr, curl_multi_cleanup};
};

}
