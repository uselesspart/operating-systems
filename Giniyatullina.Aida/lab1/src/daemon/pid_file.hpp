#pragma once

#include <sys/types.h>

#include <string>

namespace lab1::pidfile {

/// A pid that does not belong to this executable is never signalled.
bool stopPrevious(const std::string& path, const std::string& executablePath);

bool write(const std::string& path, pid_t pid);

/// Removes the file only if it still contains this process's pid.
void removeOwned(const std::string& path, pid_t pid);

}  // namespace lab1::pidfile