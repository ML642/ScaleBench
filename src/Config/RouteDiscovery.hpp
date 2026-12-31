#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <string>

namespace scalebench {

// Request path -> display template without generated values.
using RouteCandidates = std::map<std::string, std::string>;

// An empty valid specification is authoritative, even if it has no public GETs.
std::optional<RouteCandidates> openapi_routes(const std::string& document);
RouteCandidates source_routes(const std::filesystem::path& context);

}
