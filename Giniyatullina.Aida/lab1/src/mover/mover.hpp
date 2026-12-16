#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace lab1 {

struct MoveReport {
    std::size_t moved = 0;
    std::size_t skipped = 0;
    std::vector<std::string> errors;
};

/// Moves every entry of source into destination. Files replace destination
/// files, directories merge, and any other conflict is skipped and reported.
MoveReport moveContents(const std::string& source, const std::string& destination);

}  // namespace lab1