#include "daemon/pid_file.hpp"

#include <unistd.h>

#include <string>

#include "temp_dir.hpp"
#include "test_harness.hpp"

LAB1_TEST(PidFileWritesCurrentProcess) {
    test::TempDir temporary;
    const std::string path = temporary.path("daemon.pid");

    CHECK(lab1::pidfile::write(path, getpid()));
    CHECK_EQ(test::readFile(path),
             std::to_string(static_cast<long>(getpid())) + "\n");
}

LAB1_TEST(PidFileRemovesOnlyItsOwnFile) {
    test::TempDir temporary;
    const std::string path = temporary.path("daemon.pid");
    CHECK(lab1::pidfile::write(path, getpid()));

    lab1::pidfile::removeOwned(path, getpid() + 1);
    CHECK(test::exists(path));

    lab1::pidfile::removeOwned(path, getpid());
    CHECK(!test::exists(path));
}

LAB1_TEST(PidFileIgnoresStaleProcess) {
    test::TempDir temporary;
    const std::string path = temporary.path("daemon.pid");
    test::writeFile(path, "999999\n");

    CHECK(lab1::pidfile::stopPrevious(path, "/nonexistent/executable"));
    CHECK(test::exists(path));
}

LAB1_TEST(PidFileIgnoresCorruptedFile) {
    test::TempDir temporary;
    const std::string path = temporary.path("daemon.pid");
    test::writeFile(path, "not a pid\n");
    CHECK(lab1::pidfile::stopPrevious(path, "/nonexistent/executable"));
}

LAB1_TEST(PidFileIgnoresForeignProcess) {
    test::TempDir temporary;
    const std::string path = temporary.path("daemon.pid");
    test::writeFile(path, std::to_string(static_cast<long>(getpid())) + "\n");

    // The executable path differs from this test binary, so the pid must not be
    // signalled even though the process exists.
    CHECK(lab1::pidfile::stopPrevious(path, "/nonexistent/executable"));
}
LAB1_TEST(PidFileIgnoresPidOne) {
    test::TempDir temporary;
    const std::string path = temporary.path("daemon.pid");
    test::writeFile(path, "1\n");
    CHECK(lab1::pidfile::stopPrevious(path, "/nonexistent/executable"));
}

LAB1_TEST(PidFileIgnoresDirectory) {
    test::TempDir temporary;
    const std::string path = temporary.path("daemon.pid");
    test::makeDirectory(path);
    CHECK(lab1::pidfile::stopPrevious(path, "/nonexistent/executable"));
}
LAB1_TEST(PidFileIgnoresTooLongPid) {
    test::TempDir temporary;
    const std::string path = temporary.path("daemon.pid");
    test::writeFile(path, std::string(5000, '9') + "\n");
    CHECK(lab1::pidfile::stopPrevious(path, "/nonexistent/executable"));
}