#pragma once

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
};

class HttpClient {
public:
    HttpClient(const std::vector<std::string>& urls, int concurrency);
    ~HttpClient();
    void wait_ready(const volatile std::sig_atomic_t& interrupted);
    bool available() const { return !available_.empty(); }
    bool busy() const { return available_.size() != handles_.size(); }
    void send(std::size_t replica);
    void perform();
    std::optional<HttpResult> next_result();
    void poll(std::chrono::milliseconds timeout);

private:
    using Request = std::unique_ptr<CURL, decltype(&curl_easy_cleanup)>;
    struct Target {
        std::string url;
        std::size_t index;
    };
    void target(CURL* handle, std::size_t replica);
    std::vector<Target> targets_;
    std::vector<Request> handles_;
    std::vector<CURL*> available_;
    std::unique_ptr<CURLM, decltype(&curl_multi_cleanup)> multi_{nullptr, curl_multi_cleanup};
};

}
