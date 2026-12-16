#include "config/config.hpp"

#include <sstream>
#include <string>
#include <vector>

#include "temp_dir.hpp"
#include "test_harness.hpp"

namespace {

std::vector<lab1::Rule> parse(const std::string& text) {
    std::istringstream input(text);
    std::vector<lab1::Rule> rules;
    std::string error;
    if (!lab1::parseConfig(input, rules, error)) {
        throw test::Failure("unexpected parse error: " + error);
    }
    return rules;
}

std::string parseError(const std::string& text) {
    std::istringstream input(text);
    std::vector<lab1::Rule> rules;
    std::string error;
    if (lab1::parseConfig(input, rules, error)) {
        throw test::Failure("expected a parse error for: " + text);
    }
    return error;
}

}  // namespace

LAB1_TEST(ConfigParsesRulesWithIntervals) {
    const std::vector<lab1::Rule> rules = parse("a b 5\n/path/source /path/target 600\n");
    CHECK_EQ(rules.size(), static_cast<std::size_t>(2));
    CHECK_EQ(rules[0].source, std::string("a"));
    CHECK_EQ(rules[0].destination, std::string("b"));
    CHECK_EQ(rules[0].intervalSeconds, 5);
    CHECK_EQ(rules[0].line, static_cast<std::size_t>(1));
    CHECK_EQ(rules[1].line, static_cast<std::size_t>(2));
    CHECK_EQ(rules[1].intervalSeconds, 600);
}

LAB1_TEST(ConfigIgnoresCommentsAndBlankLines) {
    const std::vector<lab1::Rule> rules =
        parse("# comment\n\n   \n\t# another\na b 1 # inline comment\r\n");
    CHECK_EQ(rules.size(), static_cast<std::size_t>(1));
    CHECK_EQ(rules[0].line, static_cast<std::size_t>(5));
}

LAB1_TEST(ConfigKeepsQuotedPathsWithSpaces) {
    const std::vector<lab1::Rule> rules =
        parse("\"/tmp/source dir\" \"/tmp/target dir\" 7\n");
    CHECK_EQ(rules.size(), static_cast<std::size_t>(1));
    CHECK_EQ(rules[0].source, std::string("/tmp/source dir"));
    CHECK_EQ(rules[0].destination, std::string("/tmp/target dir"));
}

LAB1_TEST(ConfigUnescapesQuotesAndBackslashes) {
    const std::vector<lab1::Rule> rules = parse("\"a\\\"b\" \"c\\\\d\" 1\n");
    CHECK_EQ(rules[0].source, std::string("a\"b"));
    CHECK_EQ(rules[0].destination, std::string("c\\d"));
}

LAB1_TEST(ConfigAcceptsBoundaryIntervals) {
    const std::vector<lab1::Rule> rules = parse("a b 1\nc d 1000000\n");
    CHECK_EQ(rules[0].intervalSeconds, 1);
    CHECK_EQ(rules[1].intervalSeconds, 1000000);
}

LAB1_TEST(ConfigRejectsWrongFieldCount) {
    const std::string error = parseError("a b\n");
    CHECK(error.find("line 1") != std::string::npos);
    CHECK(error.find("got 2 field(s)") != std::string::npos);
    parseError("a b 5 extra\n");
    parseError("a\n");
}

LAB1_TEST(ConfigRejectsBadIntervals) {
    for (const char* interval : {"0", "-1", "abc", "5s", "99999999999999999999"}) {
        parseError(std::string("a b ") + interval + "\n");
    }
}

LAB1_TEST(ConfigRejectsUnterminatedQuote) {
    parseError("\"a b 5\n");
    parseError("\"a\"b c 5\n");
}

LAB1_TEST(ConfigAllowsEmptyFile) {
    const std::vector<lab1::Rule> rules =
        parse("# only comments\n\n");
    CHECK(rules.empty());
}

LAB1_TEST(ResolveRulesUsesConfigurationDirectory) {
    test::TempDir temporary;
    test::makeDirectory(temporary.path("source"));
    test::makeDirectory(temporary.path("target"));
    test::makeDirectory(temporary.path("nested/inside"));

    std::vector<lab1::Rule> rules;
    std::istringstream input("source target 5\nnested/inside target 10\n");
    std::string error;
    CHECK(lab1::parseConfig(input, rules, error));
    CHECK(lab1::resolveRules(rules, temporary.path(), error));

    CHECK_EQ(rules[0].source, temporary.path("source"));
    CHECK_EQ(rules[0].destination, temporary.path("target"));
    CHECK_EQ(rules[1].source, temporary.path("nested/inside"));
}

LAB1_TEST(ResolveRulesCollapsesRelativeParentSegments) {
    test::TempDir temporary;
    test::makeDirectory(temporary.path("work/source"));
    test::makeDirectory(temporary.path("target"));

    std::vector<lab1::Rule> rules;
    std::istringstream input("work/../work/source target 5\n");
    std::string error;
    CHECK(lab1::parseConfig(input, rules, error));
    CHECK(lab1::resolveRules(rules, temporary.path(), error));
    CHECK_EQ(rules[0].source, temporary.path("work/source"));
}

LAB1_TEST(ResolveRulesRejectsMissingFolder) {
    test::TempDir temporary;
    std::vector<lab1::Rule> rules;
    std::istringstream input("missing target 5\n");
    std::string error;
    CHECK(lab1::parseConfig(input, rules, error));
    CHECK(!lab1::resolveRules(rules, temporary.path(), error));
    CHECK(error.find("line 1") != std::string::npos);
    CHECK(error.find("cannot resolve folder") != std::string::npos);
}

LAB1_TEST(ResolveRulesRejectsFileInsteadOfDirectory) {
    test::TempDir temporary;
    test::makeDirectory(temporary.path("target"));
    test::writeFile(temporary.path("plain"), "x");

    std::vector<lab1::Rule> rules;
    std::istringstream input("plain target 5\n");
    std::string error;
    CHECK(lab1::parseConfig(input, rules, error));
    CHECK(!lab1::resolveRules(rules, temporary.path(), error));
    CHECK(error.find("is not a directory") != std::string::npos);
}

LAB1_TEST(ResolveRulesRejectsSameFolder) {
    test::TempDir temporary;
    test::makeDirectory(temporary.path("source"));

    std::vector<lab1::Rule> rules;
    std::istringstream input("source ./source 5\n");
    std::string error;
    CHECK(lab1::parseConfig(input, rules, error));
    CHECK(!lab1::resolveRules(rules, temporary.path(), error));
    CHECK(error.find("same directory") != std::string::npos);
}

LAB1_TEST(ResolveRulesRejectsDestinationInsideSource) {
    test::TempDir temporary;
    test::makeDirectory(temporary.path("source/inner"));

    std::vector<lab1::Rule> rules;
    std::istringstream input("source source/inner 5\n");
    std::string error;
    CHECK(lab1::parseConfig(input, rules, error));
    CHECK(!lab1::resolveRules(rules, temporary.path(), error));
    CHECK(error.find("inside folder1") != std::string::npos);
}

LAB1_TEST(ResolveRulesRejectsRoot) {
    std::vector<lab1::Rule> rules;
    std::istringstream input("/ /tmp 5\n");
    std::string error;
    CHECK(lab1::parseConfig(input, rules, error));
    CHECK(!lab1::resolveRules(rules, "/", error));
    CHECK(error.find("root directory") != std::string::npos);
}

LAB1_TEST(LoadConfigReadsAndResolvesFile) {
    test::TempDir temporary;
    test::makeDirectory(temporary.path("source"));
    test::makeDirectory(temporary.path("target"));
    test::writeFile(temporary.path("lab1.conf"), "source target 3\n");

    std::vector<lab1::Rule> rules;
    std::string error;
    CHECK(lab1::loadConfig(temporary.path("lab1.conf"), rules, error));
    CHECK_EQ(rules.size(), static_cast<std::size_t>(1));
    CHECK_EQ(rules[0].source, temporary.path("source"));
    CHECK_EQ(rules[0].destination, temporary.path("target"));
    CHECK_EQ(rules[0].intervalSeconds, 3);
}

LAB1_TEST(LoadConfigRejectsMissingFile) {
    std::vector<lab1::Rule> rules;
    std::string error;
    CHECK(!lab1::loadConfig("/nonexistent/lab1.conf", rules, error));
    CHECK(error.find("cannot resolve") != std::string::npos);
}

LAB1_TEST(LoadConfigKeepsRulesUntouchedOnError) {
    test::TempDir temporary;
    test::makeDirectory(temporary.path("source"));
    test::makeDirectory(temporary.path("target"));
    test::writeFile(temporary.path("good.conf"), "source target 3\n");
    test::writeFile(temporary.path("bad.conf"), "source target 0\n");

    std::vector<lab1::Rule> rules;
    std::string error;
    CHECK(lab1::loadConfig(temporary.path("good.conf"), rules, error));
    const std::size_t sizeBefore = rules.size();
    CHECK(!lab1::loadConfig(temporary.path("bad.conf"), rules, error));
    CHECK_EQ(rules.size(), sizeBefore);
    CHECK_EQ(rules[0].intervalSeconds, 3);
}
LAB1_TEST(ResolveRulesResolvesQuotedPathWithSpaces) {
    test::TempDir temporary;
    test::makeDirectory(temporary.path("source dir"));
    test::makeDirectory(temporary.path("target"));

    std::vector<lab1::Rule> rules;
    std::istringstream input("\"source dir\" target 5\n");
    std::string error;
    CHECK(lab1::parseConfig(input, rules, error));
    CHECK(lab1::resolveRules(rules, temporary.path(), error));
    CHECK_EQ(rules[0].source, temporary.path("source dir"));
    CHECK_EQ(rules[0].destination, temporary.path("target"));
}

LAB1_TEST(LoadConfigRejectsDirectory) {
    test::TempDir temporary;
    test::makeDirectory(temporary.path("config-directory"));

    std::vector<lab1::Rule> rules;
    std::string error;
    CHECK(!lab1::loadConfig(temporary.path("config-directory"), rules, error));
    CHECK(!error.empty());
}