#include "common/common.hpp"

#include <cerrno>
#include <cstdlib>

namespace lab1 {

std::string joinPath(const std::string& directory, const std::string& name) {
    if (directory.empty() || directory.back() == '/') {
        return directory + name;
    }
    return directory + '/' + name;
}

std::string directoryOf(const std::string& path) {
    const std::size_t slash = path.find_last_of('/');
    if (slash == std::string::npos || slash == 0) {
        return std::string("/");
    }
    return path.substr(0, slash);
}

bool parseInteger(const std::string& text, int minimum, int maximum, int& value) {
    if (text.empty()) {
        return false;
    }

    errno = 0;
    char* end = nullptr;
    const long parsed = std::strtol(text.c_str(), &end, 10);
    if (errno != 0 || end == text.c_str() || *end != '\0' || parsed < minimum ||
        parsed > maximum) {
        return false;
    }

    value = static_cast<int>(parsed);
    return true;
}

bool resolvePath(const std::string& path, std::string& resolved) {
    char* canonical = realpath(path.c_str(), nullptr);
    if (canonical == nullptr) {
        return false;
    }
    resolved.assign(canonical);
    std::free(canonical);
    return true;
}

}  // namespace lab1