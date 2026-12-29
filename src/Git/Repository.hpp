#pragma once

#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>

namespace scalebench {

class Repository {
public:
    explicit Repository(const std::string& path) : path_(path) {}

    std::string resolve(const std::string& ref) const;

    struct CloseFile {
        void operator()(std::FILE* file) const { std::fclose(file); }
    };
    using Archive = std::unique_ptr<std::FILE, CloseFile>;
    Archive archive(const std::string& commit) const;

private:
    std::string path_;
};

// Own a private directory for one run. Relative Compose paths and build
// contexts resolve against the archived tree, without modifying a checkout.
class Snapshot {
public:
    Snapshot();
    Snapshot(const Snapshot&) = delete;
    Snapshot& operator=(const Snapshot&) = delete;
    ~Snapshot();

    void extract(std::FILE& archive);
    std::string file(const std::string& relative) const;
    const std::string& root() const { return root_; }

private:
    std::string root_;
};

}
