#include "common/common.hpp"

#include <string>

#include "temp_dir.hpp"
#include "test_harness.hpp"

LAB1_TEST(CommonJoinsPaths) {
    CHECK_EQ(lab1::joinPath("/tmp/base", "file"), std::string("/tmp/base/file"));
    CHECK_EQ(lab1::joinPath("/tmp/base/", "file"), std::string("/tmp/base/file"));
    CHECK_EQ(lab1::joinPath("relative", "file"), std::string("relative/file"));
}

LAB1_TEST(CommonFindsDirectoryOfPath) {
    CHECK_EQ(lab1::directoryOf("/tmp/base/file"), std::string("/tmp/base"));
    CHECK_EQ(lab1::directoryOf("/file"), std::string("/"));
    CHECK_EQ(lab1::directoryOf("file"), std::string("/"));
}

LAB1_TEST(CommonParsesIntegersStrictly) {
    int value = 0;
    CHECK(lab1::parseInteger("42", 1, 100, value));
    CHECK_EQ(value, 42);
    CHECK(!lab1::parseInteger("0", 1, 100, value));
    CHECK(!lab1::parseInteger("101", 1, 100, value));
    CHECK(!lab1::parseInteger("4x", 1, 100, value));
    CHECK(!lab1::parseInteger("", 1, 100, value));
    CHECK(!lab1::parseInteger("-5", 1, 100, value));
}

LAB1_TEST(CommonResolvesExistingPath) {
    test::TempDir temporary;
    std::string resolved;
    CHECK(lab1::resolvePath(temporary.path(), resolved));
    CHECK_EQ(resolved, temporary.path());
    CHECK(!lab1::resolvePath(temporary.path("missing"), resolved));
}