#include "Repository.hpp"
#include "System/Command.hpp"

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

}
