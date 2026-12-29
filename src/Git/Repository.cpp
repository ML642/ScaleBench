#include "Repository.hpp"
#include "System/Command.hpp"

#include <cstdlib>
#include <iostream>
#include <stdexcept>

namespace scalebench {

std::string Repository::resolve(const std::string& ref) const {
    try {
        return command_output({"git", "-C", path_, "rev-parse", "--verify",
                               "--end-of-options", ref + "^{commit}"});
    } catch (const std::exception& e) {
        throw std::runtime_error("Cannot resolve " + ref + " in " + path_ + ": " + e.what());
    }
}

Repository::Archive Repository::archive(const std::string& commit) const {
    Archive file(std::tmpfile());
    if (!file) throw std::runtime_error("Cannot create temporary Git archive");
    run_command({"git", "-C", path_, "archive", "--format=tar", commit}, nullptr, file.get());
    std::rewind(file.get());
    return file;
}

Snapshot::Snapshot() {
    root_ = (std::filesystem::temp_directory_path() / "scalebench-XXXXXX").string();
    if (!mkdtemp(root_.data())) throw std::runtime_error("Cannot create temporary Git snapshot");
}

void Snapshot::extract(std::FILE& archive) {
    run_command({"tar", "--extract", "--file=-", "--no-same-owner", "--no-same-permissions",
                 "--directory", root_}, &archive);
}

std::string Snapshot::file(const std::string& relative) const {
    namespace fs = std::filesystem;
    const auto root = fs::canonical(root_);
    const auto file = fs::weakly_canonical(root / relative);
    const auto path = file.lexically_relative(root);
    if (path.empty() || *path.begin() == ".." || !fs::is_regular_file(file))
        throw std::invalid_argument("Expected a file inside the Git snapshot: " + relative);
    return file.string();
}

Snapshot::~Snapshot() {
    std::error_code error;
    std::filesystem::remove_all(root_, error);
    if (error) std::cerr << "Cannot remove snapshot " << root_ << ": " << error.message() << '\n';
}

}
