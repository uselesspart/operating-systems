#pragma once

#include <cstddef>
#include <iosfwd>
#include <string>
#include <vector>

namespace lab1 {

struct Rule {
    std::string source;
    std::string destination;
    int intervalSeconds = 0;
    std::size_t line = 0;
};

bool parseConfig(std::istream& input, std::vector<Rule>& rules, std::string& error);
bool resolveRules(std::vector<Rule>& rules, const std::string& configDirectory,
                  std::string& error);
bool loadConfig(const std::string& path, std::vector<Rule>& rules, std::string& error);

}  // namespace lab1