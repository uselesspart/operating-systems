#pragma once

#include <string>

namespace lab1 {

std::string joinPath(const std::string& directory, const std::string& name);
std::string directoryOf(const std::string& path);
bool parseInteger(const std::string& text, int minimum, int maximum, int& value);
bool resolvePath(const std::string& path, std::string& resolved);

}  // namespace lab1