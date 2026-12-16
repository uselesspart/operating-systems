#include "config/config.hpp"

#include <sys/stat.h>

#include <cerrno>
#include <cstring>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

#include "common/common.hpp"

namespace lab1 {
namespace {

constexpr int kMinIntervalSeconds = 1;

bool isSpace(char character) {
    return character == ' ' || character == '\t' || character == '\r' || character == '\n' ||
           character == '\v' || character == '\f';
}

bool tokenize(const std::string& line, std::vector<std::string>& fields, std::string& error) {
    std::size_t position = 0;
    while (position < line.size()) {
        while (position < line.size() && isSpace(line[position])) {
            ++position;
        }
        if (position == line.size() || line[position] == '#') {
            break;
        }

        std::string field;
        if (line[position] == '"') {
            ++position;
            bool closed = false;
            while (position < line.size()) {
                const char character = line[position];
                if (character == '\\' && position + 1 < line.size() &&
                    (line[position + 1] == '"' || line[position + 1] == '\\')) {
                    field += line[position + 1];
                    position += 2;
                    continue;
                }
                if (character == '"') {
                    ++position;
                    closed = true;
                    break;
                }
                field += character;
                ++position;
            }
            if (!closed) {
                error = "unterminated quoted field";
                return false;
            }
            if (position < line.size() && !isSpace(line[position]) && line[position] != '#') {
                error = "unexpected text after a quoted field";
                return false;
            }
        } else {
            while (position < line.size() && !isSpace(line[position]) &&
                   line[position] != '#') {
                field += line[position];
                ++position;
            }
        }

        if (field.empty()) {
            error = "empty field";
            return false;
        }
        fields.push_back(field);
    }
    return true;
}

bool resolveFolder(const std::string& configDirectory, const std::string& field,
                   std::string& resolved, std::string& error) {
    const std::string joined =
        (!field.empty() && field.front() == '/') ? field : joinPath(configDirectory, field);

    if (!resolvePath(joined, resolved)) {
        error = "cannot resolve folder '" + field + "': " + std::strerror(errno);
        return false;
    }

    struct stat info {};
    if (stat(resolved.c_str(), &info) == -1 || !S_ISDIR(info.st_mode)) {
        error = "'" + field + "' is not a directory";
        return false;
    }
    if (resolved == "/") {
        error = "the root directory cannot be used as a move endpoint";
        return false;
    }
    return true;
}

}  // namespace

bool parseConfig(std::istream& input, std::vector<Rule>& rules, std::string& error) {
    std::vector<Rule> parsed;
    std::string line;
    std::size_t lineNumber = 0;

    while (std::getline(input, line)) {
        ++lineNumber;
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }

        std::vector<std::string> fields;
        std::string fieldError;
        if (!tokenize(line, fields, fieldError)) {
            error = "line " + std::to_string(lineNumber) + ": " + fieldError;
            return false;
        }
        if (fields.empty()) {
            continue;
        }
        if (fields.size() != 3) {
            error = "line " + std::to_string(lineNumber) +
                    ": expected 'folder1 folder2 time', got " + std::to_string(fields.size()) +
                    " field(s)";
            return false;
        }

        Rule rule;
        rule.source = fields[0];
        rule.destination = fields[1];
        rule.line = lineNumber;
        if (!parseInteger(fields[2], kMinIntervalSeconds,
                          std::numeric_limits<int>::max(), rule.intervalSeconds)) {
            error = "line " + std::to_string(lineNumber) + ": '" + fields[2] +
                    "' is not a positive interval in seconds";
            return false;
        }
        parsed.push_back(rule);
    }

    if (input.bad()) {
        error = "error while reading the configuration";
        return false;
    }

    rules.swap(parsed);
    return true;
}

bool resolveRules(std::vector<Rule>& rules, const std::string& configDirectory,
                  std::string& error) {
    for (Rule& rule : rules) {
        const std::string prefix = "line " + std::to_string(rule.line) + ": ";

        std::string source;
        std::string destination;
        std::string folderError;
        if (!resolveFolder(configDirectory, rule.source, source, folderError)) {
            error = prefix + folderError;
            return false;
        }
        if (!resolveFolder(configDirectory, rule.destination, destination, folderError)) {
            error = prefix + folderError;
            return false;
        }

        if (source == destination) {
            error = prefix + "folder1 and folder2 are the same directory '" + source + "'";
            return false;
        }
        if (destination.compare(0, source.size() + 1, source + "/") == 0) {
            error = prefix + "folder2 '" + destination + "' is located inside folder1 '" +
                    source + "'";
            return false;
        }


        rule.source = source;
        rule.destination = destination;
    }
    return true;
}

bool loadConfig(const std::string& path, std::vector<Rule>& rules, std::string& error) {
    std::string absolutePath;
    if (!resolvePath(path, absolutePath)) {
        error = "cannot resolve the configuration file '" + path + "': " +
                std::strerror(errno);
        return false;
    }

    std::ifstream file(absolutePath);
    if (!file.is_open()) {
        error = "cannot open the configuration file '" + absolutePath + "': " +
                std::strerror(errno);
        return false;
    }

    std::vector<Rule> parsed;
    if (!parseConfig(file, parsed, error)) {
        return false;
    }
    if (!resolveRules(parsed, directoryOf(absolutePath), error)) {
        return false;
    }

    rules.swap(parsed);
    return true;
}

}  // namespace lab1