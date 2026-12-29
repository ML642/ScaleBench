#pragma once

#include "Config/Options.hpp"
#include "Http/Target.hpp"

#include <csignal>
#include <initializer_list>
#include <string>
#include <vector>

namespace scalebench {

class ComposeProject {
public:
    explicit ComposeProject(std::string file);
    ComposeProject(const ComposeProject&) = delete;
    ComposeProject& operator=(const ComposeProject&) = delete;
    ~ComposeProject();

    std::vector<HttpTarget> start(const std::vector<ServiceConfig>& services,
                                  const volatile std::sig_atomic_t& interrupted);
    void stop();

private:
    std::vector<std::string> command(std::initializer_list<std::string> args) const;
    std::string file_;
    std::string project_;
    bool started_ = false;
};

}
