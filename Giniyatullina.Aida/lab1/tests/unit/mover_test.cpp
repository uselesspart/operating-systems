#include "mover/mover.hpp"

#include <sys/stat.h>
#include <unistd.h>

#include <filesystem>
#include <string>

#include "temp_dir.hpp"
#include "test_harness.hpp"

namespace {

std::size_t entryCount(const std::string& path) {
    std::size_t count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(path)) {
        (void)entry;
        ++count;
    }
    return count;
}

}  // namespace

LAB1_TEST(MoverMovesRegularFiles) {
    test::TempDir temporary;
    test::makeDirectory(temporary.path("source"));
    test::makeDirectory(temporary.path("target"));
    test::writeFile(temporary.path("source/a.txt"), "a");
    test::writeFile(temporary.path("source/b.txt"), "b");

    const lab1::MoveReport report =
        lab1::moveContents(temporary.path("source"), temporary.path("target"));
    CHECK_EQ(report.moved, static_cast<std::size_t>(2));
    CHECK_EQ(report.skipped, static_cast<std::size_t>(0));
    CHECK(report.errors.empty());
    CHECK_EQ(entryCount(temporary.path("source")), static_cast<std::size_t>(0));
    CHECK_EQ(test::readFile(temporary.path("target/a.txt")), std::string("a"));
    CHECK_EQ(test::readFile(temporary.path("target/b.txt")), std::string("b"));
}

LAB1_TEST(MoverMovesWholeDirectoryTree) {
    test::TempDir temporary;
    test::makeDirectory(temporary.path("source/sub/deeper"));
    test::makeDirectory(temporary.path("target"));
    test::writeFile(temporary.path("source/sub/deeper/file.txt"), "text");

    const lab1::MoveReport report =
        lab1::moveContents(temporary.path("source"), temporary.path("target"));
    CHECK_EQ(report.moved, static_cast<std::size_t>(1));
    CHECK_EQ(test::readFile(temporary.path("target/sub/deeper/file.txt")),
             std::string("text"));
    CHECK_EQ(entryCount(temporary.path("source")), static_cast<std::size_t>(0));
}

LAB1_TEST(MoverMergesDirectoriesWithTheSameName) {
    test::TempDir temporary;
    test::makeDirectory(temporary.path("source/shared"));
    test::makeDirectory(temporary.path("target/shared"));
    test::writeFile(temporary.path("source/shared/new.txt"), "new");
    test::writeFile(temporary.path("target/shared/kept.txt"), "kept");

    const lab1::MoveReport report =
        lab1::moveContents(temporary.path("source"), temporary.path("target"));
    CHECK(report.errors.empty());
    CHECK_EQ(report.skipped, static_cast<std::size_t>(0));
    CHECK_EQ(test::readFile(temporary.path("target/shared/new.txt")), std::string("new"));
    CHECK_EQ(test::readFile(temporary.path("target/shared/kept.txt")),
             std::string("kept"));
    CHECK_EQ(entryCount(temporary.path("source")), static_cast<std::size_t>(0));
}

LAB1_TEST(MoverOverwritesFileWithTheSameName) {
    test::TempDir temporary;
    test::makeDirectory(temporary.path("source"));
    test::makeDirectory(temporary.path("target"));
    test::writeFile(temporary.path("source/file.txt"), "source");
    test::writeFile(temporary.path("target/file.txt"), "target");

    const lab1::MoveReport report =
        lab1::moveContents(temporary.path("source"), temporary.path("target"));
    CHECK_EQ(report.moved, static_cast<std::size_t>(1));
    CHECK_EQ(report.skipped, static_cast<std::size_t>(0));
    CHECK_EQ(test::readFile(temporary.path("target/file.txt")), std::string("source"));
}

LAB1_TEST(MoverSkipsDirectoryToFileConflict) {
    test::TempDir temporary;
    test::makeDirectory(temporary.path("source/conflict"));
    test::makeDirectory(temporary.path("target"));
    test::writeFile(temporary.path("source/conflict/inside.txt"), "data");
    test::writeFile(temporary.path("target/conflict"), "file");

    const lab1::MoveReport report =
        lab1::moveContents(temporary.path("source"), temporary.path("target"));
    CHECK_EQ(report.moved, static_cast<std::size_t>(0));
    CHECK_EQ(report.skipped, static_cast<std::size_t>(1));
    CHECK_EQ(report.errors.size(), static_cast<std::size_t>(1));
    CHECK_EQ(test::readFile(temporary.path("target/conflict")), std::string("file"));
    CHECK_EQ(test::readFile(temporary.path("source/conflict/inside.txt")),
             std::string("data"));
}

LAB1_TEST(MoverMovesSymbolicLinkWithoutFollowingIt) {
    test::TempDir temporary;
    test::makeDirectory(temporary.path("source"));
    test::makeDirectory(temporary.path("target"));
    test::writeFile(temporary.path("outside.txt"), "target data");
    CHECK_EQ(symlink(temporary.path("outside.txt").c_str(),
                     temporary.path("source/link").c_str()),
             0);

    const lab1::MoveReport report =
        lab1::moveContents(temporary.path("source"), temporary.path("target"));
    CHECK_EQ(report.moved, static_cast<std::size_t>(1));

    struct stat info {};
    CHECK_EQ(lstat(temporary.path("target/link").c_str(), &info), 0);
    CHECK(S_ISLNK(info.st_mode));
    CHECK_EQ(test::readFile(temporary.path("outside.txt")), std::string("target data"));
}

LAB1_TEST(MoverHandlesEmptySource) {
    test::TempDir temporary;
    test::makeDirectory(temporary.path("source"));
    test::makeDirectory(temporary.path("target"));

    const lab1::MoveReport report =
        lab1::moveContents(temporary.path("source"), temporary.path("target"));
    CHECK_EQ(report.moved, static_cast<std::size_t>(0));
    CHECK_EQ(report.skipped, static_cast<std::size_t>(0));
    CHECK(report.errors.empty());
}

LAB1_TEST(MoverCopiesAcrossFileSystems) {
    struct stat first {};
    struct stat second {};
    if (stat("/dev/shm", &first) == -1 || stat("/tmp", &second) == -1 ||
        first.st_dev == second.st_dev) {
        return;
    }

    test::TempDir source("/dev/shm");
    test::TempDir target("/tmp");
    test::makeDirectory(source.path("sub"));
    test::writeFile(source.path("file.txt"), "across");
    test::writeFile(source.path("sub/nested.txt"), "nested");
    CHECK_EQ(symlink("file.txt", source.path("link").c_str()), 0);

    const lab1::MoveReport report = lab1::moveContents(source.path(), target.path());
    CHECK(report.errors.empty());
    CHECK_EQ(report.skipped, static_cast<std::size_t>(0));
    CHECK_EQ(test::readFile(target.path("file.txt")), std::string("across"));
    CHECK_EQ(test::readFile(target.path("sub/nested.txt")), std::string("nested"));
    CHECK_EQ(entryCount(source.path()), static_cast<std::size_t>(0));

    struct stat info {};
    CHECK_EQ(lstat(target.path("link").c_str(), &info), 0);
    CHECK(S_ISLNK(info.st_mode));
}
LAB1_TEST(MoverSkipsFileToDirectoryConflict) {
    test::TempDir temporary;
    test::makeDirectory(temporary.path("source"));
    test::makeDirectory(temporary.path("target/conflict"));
    test::writeFile(temporary.path("source/conflict"), "file");
    test::writeFile(temporary.path("target/conflict/inside.txt"), "data");

    const lab1::MoveReport report =
        lab1::moveContents(temporary.path("source"), temporary.path("target"));
    CHECK_EQ(report.moved, static_cast<std::size_t>(0));
    CHECK_EQ(report.skipped, static_cast<std::size_t>(1));
    CHECK_EQ(test::readFile(temporary.path("source/conflict")), std::string("file"));
    CHECK_EQ(test::readFile(temporary.path("target/conflict/inside.txt")),
             std::string("data"));
}

LAB1_TEST(MoverMergesNestedDirectories) {
    test::TempDir temporary;
    test::makeDirectory(temporary.path("source/shared/sub"));
    test::makeDirectory(temporary.path("target/shared/sub"));
    test::writeFile(temporary.path("source/shared/sub/new.txt"), "new");
    test::writeFile(temporary.path("target/shared/sub/kept.txt"), "kept");

    const lab1::MoveReport report =
        lab1::moveContents(temporary.path("source"), temporary.path("target"));
    CHECK(report.errors.empty());
    CHECK_EQ(test::readFile(temporary.path("target/shared/sub/new.txt")),
             std::string("new"));
    CHECK_EQ(test::readFile(temporary.path("target/shared/sub/kept.txt")),
             std::string("kept"));
}