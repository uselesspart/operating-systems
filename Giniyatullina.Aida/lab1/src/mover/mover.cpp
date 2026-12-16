#include "mover/mover.hpp"

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <string>
#include <vector>

#include "common/common.hpp"

namespace lab1 {
namespace {

constexpr std::size_t kBufferSize = 64 * 1024;

void addError(MoveReport& report, const std::string& message) {
    report.errors.push_back(message);
}

bool listDirectory(const std::string& path, std::vector<std::string>& names,
                   MoveReport& report) {
    DIR* directory = opendir(path.c_str());
    if (directory == nullptr) {
        addError(report, "cannot open directory '" + path + "': " + std::strerror(errno));
        return false;
    }

    errno = 0;
    while (struct dirent* entry = readdir(directory)) {
        const std::string name = entry->d_name;
        if (name != "." && name != "..") {
            names.push_back(name);
        }
    }
    const int readError = errno;
    closedir(directory);
    if (readError != 0) {
        addError(report, "cannot read directory '" + path + "': " +
                             std::strerror(readError));
        return false;
    }

    std::sort(names.begin(), names.end());
    return true;
}

bool copyFile(const std::string& source, const std::string& destination, mode_t mode,
              std::string& error) {
    const int input = open(source.c_str(), O_RDONLY | O_CLOEXEC);
    if (input == -1) {
        error = "cannot open '" + source + "': " + std::strerror(errno);
        return false;
    }

    const int output =
        open(destination.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, mode & 07777);
    if (output == -1) {
        error = "cannot create '" + destination + "': " + std::strerror(errno);
        close(input);
        return false;
    }

    std::vector<char> buffer(kBufferSize);
    bool success = true;
    while (true) {
        ssize_t received = read(input, buffer.data(), buffer.size());
        if (received == -1) {
            if (errno == EINTR) {
                continue;
            }
            error = "cannot read '" + source + "': " + std::strerror(errno);
            success = false;
            break;
        }
        if (received == 0) {
            break;
        }

        ssize_t offset = 0;
        while (offset < received) {
            const ssize_t written = write(output, buffer.data() + offset,
                                          static_cast<std::size_t>(received - offset));
            if (written == -1) {
                if (errno == EINTR) {
                    continue;
                }
                error = "cannot write '" + destination + "': " + std::strerror(errno);
                success = false;
                break;
            }
            offset += written;
        }
        if (!success) {
            break;
        }
    }

    if (success && fchmod(output, mode & 07777) == -1) {
        error = "cannot set permissions on '" + destination + "': " +
                std::strerror(errno);
        success = false;
    }

    int closeError = 0;
    if (close(input) == -1) {
        closeError = errno;
    }
    if (close(output) == -1 && closeError == 0) {
        closeError = errno;
    }
    if (success && closeError != 0) {
        error = "cannot close '" + destination + "': " + std::strerror(closeError);
        success = false;
    }
    if (!success) {
        unlink(destination.c_str());
    }
    return success;
}

bool copySymbolicLink(const std::string& source, const std::string& destination,
                      std::string& error) {
    std::vector<char> target(4096);
    const ssize_t length = readlink(source.c_str(), target.data(), target.size() - 1);
    if (length == -1) {
        error = "cannot read symbolic link '" + source + "': " + std::strerror(errno);
        return false;
    }

    target[static_cast<std::size_t>(length)] = '\0';
    if (symlink(target.data(), destination.c_str()) == -1) {
        error = "cannot create symbolic link '" + destination + "': " +
                std::strerror(errno);
        return false;
    }
    return true;
}

void moveContentsInto(const std::string& source, const std::string& destination,
                      MoveReport& report);

void moveEntry(const std::string& source, const std::string& destination,
               MoveReport& report) {
    struct stat sourceInfo {};
    if (lstat(source.c_str(), &sourceInfo) == -1) {
        addError(report, "cannot inspect '" + source + "': " + std::strerror(errno));
        ++report.skipped;
        return;
    }

    struct stat destinationInfo {};
    const bool destinationExists = lstat(destination.c_str(), &destinationInfo) == 0;
    const bool sourceIsDirectory = S_ISDIR(sourceInfo.st_mode);

    if (destinationExists) {
        const bool destinationIsDirectory = S_ISDIR(destinationInfo.st_mode);
        if (sourceIsDirectory && destinationIsDirectory) {
            moveContentsInto(source, destination, report);
            if (rmdir(source.c_str()) == -1) {
                addError(report, "cannot remove merged source directory '" + source +
                                     "': " + std::strerror(errno));
                ++report.skipped;
            }
            return;
        }
        if (sourceIsDirectory != destinationIsDirectory) {
            addError(report, "cannot replace '" + destination + "' with '" + source +
                                 "': a directory conflicts with a non-directory");
            ++report.skipped;
            return;
        }
        if (unlink(destination.c_str()) == -1) {
            addError(report, "cannot replace '" + destination + "': " +
                                 std::strerror(errno));
            ++report.skipped;
            return;
        }
    }

    if (rename(source.c_str(), destination.c_str()) == 0) {
        ++report.moved;
        return;
    }
    if (errno != EXDEV) {
        addError(report, "cannot move '" + source + "' to '" + destination + "': " +
                             std::strerror(errno));
        ++report.skipped;
        return;
    }

    // EXDEV: the folders are on different file systems.
    std::string error;
    if (sourceIsDirectory) {
        if (mkdir(destination.c_str(), sourceInfo.st_mode & 07777) == -1) {
            addError(report, "cannot create '" + destination + "': " +
                                 std::strerror(errno));
            ++report.skipped;
            return;
        }
        moveContentsInto(source, destination, report);
        if (rmdir(source.c_str()) == -1) {
            addError(report, "cannot remove copied source directory '" + source +
                                 "': " + std::strerror(errno));
            ++report.skipped;
        }
        return;
    }

    bool copied = false;
    if (S_ISREG(sourceInfo.st_mode)) {
        copied = copyFile(source, destination, sourceInfo.st_mode, error);
    } else if (S_ISLNK(sourceInfo.st_mode)) {
        copied = copySymbolicLink(source, destination, error);
    } else {
        error = "cannot copy special file '" + source + "' across file systems";
    }

    if (!copied) {
        addError(report, error);
        ++report.skipped;
        return;
    }
    if (unlink(source.c_str()) == -1) {
        addError(report, "cannot remove '" + source + "': " + std::strerror(errno));
        ++report.skipped;
        return;
    }
    ++report.moved;
}

void moveContentsInto(const std::string& source, const std::string& destination,
                      MoveReport& report) {
    std::vector<std::string> names;
    if (!listDirectory(source, names, report)) {
        return;
    }

    for (const std::string& name : names) {
        moveEntry(joinPath(source, name), joinPath(destination, name), report);
    }
}

}  // namespace

MoveReport moveContents(const std::string& source, const std::string& destination) {
    MoveReport report;
    moveContentsInto(source, destination, report);
    return report;
}

}  // namespace lab1