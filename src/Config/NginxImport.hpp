#pragma once

#include <iosfwd>
#include <string>

namespace scalebench {
struct NginxImport {
    std::string file;
    int port = 80;
    std::string readiness_path;
    bool include_writes = false;
};

std::string import_nginx(std::istream& input, const NginxImport& settings, std::ostream& diagnostics);
void import_log(const NginxImport& settings);
}
