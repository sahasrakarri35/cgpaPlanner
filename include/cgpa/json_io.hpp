#pragma once

#include "cgpa/model.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cgpa {

struct LoadResult {
    std::optional<Transcript> transcript; // set only when errors is empty
    std::vector<std::string> errors;
};

// Parses and validates a transcript document (see the design doc, section 5.7).
LoadResult parse_transcript(std::string_view json_text);

// Reads and parses a file; "cannot open <path>" if it cannot be read.
LoadResult load_transcript(const std::filesystem::path& path);

// 2-space indented JSON; omits a null grade or lock.
std::string to_json_text(const Transcript& t);

bool save_transcript(const std::filesystem::path& path, const Transcript& t, std::string& error);

} // namespace cgpa
