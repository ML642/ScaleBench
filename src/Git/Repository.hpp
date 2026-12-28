#pragma once

#include <cstdio>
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

}
