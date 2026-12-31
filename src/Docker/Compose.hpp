#pragma once

#include "Config/Options.hpp"
#include "Http/Target.hpp"

#include <csignal>
#include <initializer_list>
#include <string>
#include <vector>

namespace scalebench {

std::string find_compose_file(const std::string& directory);

struct ComposeRevision {
    std::string root;
    std::string service; // Empty when the entire Compose file is versioned.
};

class ComposeProject {
public:
    explicit ComposeProject(std::string file);
    ComposeProject(const ComposeProject&) = delete;
    ComposeProject& operator=(const ComposeProject&) = delete;
    ~ComposeProject();

    std::vector<HttpTarget> start(Options& options,
                                  const volatile std::sig_atomic_t& interrupted,
                                  const ComposeRevision& revision = {});
    const std::vector<std::string>& containers() const { return containers_; }
    void stop();

private:
    std::vector<std::string> command(std::initializer_list<std::string> args) const;
    std::string file_;
    std::string project_;
    std::string comparison_override_;
    std::vector<std::string> containers_;
    bool started_ = false;
    bool quiet_ = false;
};

}
