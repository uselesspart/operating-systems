import os
import shutil
import signal
import subprocess
import tempfile
import time
import unittest

from support import DAEMON, DaemonTestCase, is_alive


class DaemonStartupTest(DaemonTestCase):
    def test_starts_and_moves_contents(self):
        self.make_directories("source/sub", "target")
        self.write_file("source/a.txt", "a")
        self.write_file("source/sub/b.txt", "b")
        self.write_config("source target 30\n")

        self.start()
        pid = self.wait_for_pid()
        self.wait_for_path("target/a.txt")
        self.wait_for_path("target/sub/b.txt")
        self.assertTrue(is_alive(pid))
        self.assertEqual(os.listdir(self.path("source")), [])

    def test_default_config_name_is_used(self):
        self.make_directories("source", "target")
        self.write_file("source/a.txt", "a")
        self.write_config("source target 30\n", name="lab1.conf")

        self.start(config_path=None)
        self.wait_for_path("target/a.txt")

    def test_invalid_config_prevents_start(self):
        self.make_directories("source", "target")
        self.write_config("source target zero\n")

        result = self.start(expect_success=False)
        self.assertNotEqual(result.returncode, 0)
        self.assertIsNone(self.read_pid())
        self.assertEqual(os.listdir(self.path("target")), [])

    def test_missing_config_prevents_start(self):
        result = self.start(config_path="missing.conf", expect_success=False)
        self.assertNotEqual(result.returncode, 0)
        self.assertIsNone(self.read_pid())

    def test_destination_inside_source_is_rejected(self):
        self.make_directories("source/inner")
        self.write_config("source source/inner 5\n")

        result = self.start(expect_success=False)
        self.assertNotEqual(result.returncode, 0)
        self.assertIsNone(self.read_pid())

    def test_missing_folder_is_rejected(self):
        self.make_directories("source")
        self.write_config("source missing 5\n")

        result = self.start(expect_success=False)
        self.assertNotEqual(result.returncode, 0)
        self.assertIsNone(self.read_pid())

    def test_help_exits_successfully(self):
        result = self.run_raw("--help")
        self.assertEqual(result.returncode, 0)
        self.assertIn("Usage:", result.stderr)

    def test_extra_arguments_are_rejected(self):
        result = self.run_raw("first.conf", "second.conf")
        self.assertNotEqual(result.returncode, 0)
        self.assertIsNone(self.read_pid())

    def test_relative_folders_are_resolved_against_config_directory(self):
        self.make_directories("configs/source", "configs/target")
        self.write_file("configs/source/a.txt", "a")
        self.write_config("source target 1\n", name="configs/lab1.conf")

        self.start(config_path=self.path("configs/lab1.conf"))
        self.wait_for_path("configs/target/a.txt")
        self.assertFalse(os.path.exists(self.path("target/a.txt")))

    def test_stale_pid_file_is_ignored(self):
        self.make_directories("source", "target")
        self.write_config("source target 30\n")
        with open(self.pid_file, "w", encoding="ascii") as pid_file:
            pid_file.write("999999\n")

        self.start()
        self.wait_for_pid()
        self.assertNotEqual(self.read_pid(), 999999)


class DaemonLifecycleTest(DaemonTestCase):
    def test_second_start_replaces_the_first_instance(self):
        self.make_directories("source", "target")
        self.write_config("source target 30\n")

        self.start()
        first = self.wait_for_pid()
        self.start()
        second = self.wait_for_pid(different_from=first)

        self.assertNotEqual(first, second)
        self.assertFalse(is_alive(first))
        self.assertEqual(self.read_pid(), second)

    def test_foreign_pid_is_not_signalled(self):
        self.make_directories("source", "target")
        self.write_config("source target 30\n")
        sleeper = self.start_sleeper()
        with open(self.pid_file, "w", encoding="ascii") as pid_file:
            pid_file.write("%d\n" % sleeper.pid)

        self.start()
        daemon_pid = self.wait_for_pid()
        self.assertIsNone(sleeper.poll(), "the daemon killed an unrelated process")
        self.assertTrue(is_alive(daemon_pid))

    def test_missing_source_at_runtime_does_not_stop_the_daemon(self):
        self.make_directories("source", "target")
        self.write_config("source target 1\n")
        self.start()
        pid = self.wait_for_pid()

        os.rmdir(self.path("source"))
        time.sleep(1.5)
        self.assertTrue(is_alive(pid), "the daemon stopped after a failed pass")

        os.makedirs(self.path("source"))
        self.write_file("source/a.txt", "a")
        self.wait_for_path("target/a.txt", timeout=4.0)

    def test_restart_after_rebuild_stops_the_old_daemon(self):
        self.make_directories("source", "target")
        self.write_config("source target 30\n")

        binary = self.path("daemon-copy")
        shutil.copy2(DAEMON, binary)
        os.chmod(binary, 0o755)
        environment = os.environ.copy()
        environment["LAB1_PID_FILE"] = self.pid_file

        def launch():
            return subprocess.run(
                [binary, "lab1.conf"],
                cwd=self.work_directory,
                env=environment,
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                text=True,
                timeout=20,
            )

        first = launch()
        self.assertEqual(first.returncode, 0, first.stderr)
        first_pid = self.wait_for_pid()

        # Replacing the file on disk makes the kernel report the running
        # executable as "... (deleted)", exactly like a rebuilt daemon.
        replacement = self.path("daemon-replacement")
        shutil.copy2(DAEMON, replacement)
        os.chmod(replacement, 0o755)
        os.replace(replacement, binary)

        second = launch()
        self.assertEqual(second.returncode, 0, second.stderr)
        second_pid = self.wait_for_pid(different_from=first_pid)
        self.assertFalse(is_alive(first_pid))
        self.assertEqual(self.read_pid(), second_pid)

    def test_sigterm_stops_the_daemon_and_removes_the_pid_file(self):
        self.make_directories("source", "target")
        self.write_config("source target 30\n")

        self.start()
        pid = self.wait_for_pid()
        self.stop(pid)
        self.assertFalse(os.path.exists(self.pid_file))
        self.assertFalse(is_alive(pid))

    def test_pid_file_of_another_instance_is_left_alone(self):
        self.make_directories("source", "target")
        self.write_config("source target 30\n")
        sleeper = self.start_sleeper()

        self.start()
        pid = self.wait_for_pid()
        with open(self.pid_file, "w", encoding="ascii") as pid_file:
            pid_file.write("%d\n" % sleeper.pid)
        os.kill(pid, signal.SIGTERM)
        self.wait_until_gone(pid)

        with open(self.pid_file, encoding="ascii") as pid_file:
            self.assertEqual(pid_file.read().strip(), str(sleeper.pid))


class DaemonScheduleTest(DaemonTestCase):
    def test_contents_are_moved_repeatedly(self):
        self.make_directories("source", "target")
        self.write_config("source target 5\n")

        self.write_file("source/first.txt", "first")
        self.start()
        self.wait_for_path("target/first.txt", timeout=3.0)

        self.write_file("source/second.txt", "second")
        time.sleep(0.5)
        self.assertEqual(
            os.listdir(self.path("source")),
            ["second.txt"],
            "the rule ran before its interval had passed",
        )
        self.wait_for_path("target/second.txt", timeout=8.0)

    def test_rules_use_their_own_intervals(self):
        self.make_directories("fast_source", "fast_target", "slow_source", "slow_target")
        self.write_config("fast_source fast_target 1\nslow_source slow_target 60\n")

        self.start()
        self.wait_for_pid()
        # The first pass runs immediately for every rule, so the files are
        # created after it to observe the periods themselves.
        time.sleep(0.5)
        self.write_file("fast_source/a.txt", "a")
        self.write_file("slow_source/b.txt", "b")

        self.wait_for_path("fast_target/a.txt", timeout=4.0)
        self.assertFalse(
            os.path.exists(self.path("slow_target/b.txt")),
            "a rule with a longer interval fired too early",
        )


class DaemonSignalTest(DaemonTestCase):
    def test_sighup_reloads_the_configuration(self):
        self.make_directories("source", "target", "other_source", "other_target")
        self.write_config("source target 2\n")
        self.start()
        pid = self.wait_for_pid()

        self.write_file("source/a.txt", "a")
        self.wait_for_path("target/a.txt", timeout=3.0)

        self.write_config("other_source other_target 1\n")
        self.write_file("other_source/b.txt", "b")
        os.kill(pid, signal.SIGHUP)
        self.wait_for_path("other_target/b.txt", timeout=3.0)

        self.write_file("source/late.txt", "late")
        time.sleep(2.5)
        self.assertEqual(
            os.listdir(self.path("source")),
            ["late.txt"],
            "the old rule is still active after the reload",
        )

    def test_empty_config_waits_for_sighup(self):
        self.write_config("# no rules yet\n")
        self.start()
        pid = self.wait_for_pid()

        self.make_directories("source", "target")
        self.write_file("source/a.txt", "a")
        self.write_config("source target 1\n")
        os.kill(pid, signal.SIGHUP)
        self.wait_for_path("target/a.txt", timeout=3.0)

    def test_invalid_reload_keeps_the_previous_configuration(self):
        self.make_directories("source", "target")
        self.write_config("source target 1\n")
        self.start()
        pid = self.wait_for_pid()

        self.write_config("source target 0\n")
        os.kill(pid, signal.SIGHUP)
        time.sleep(0.3)
        self.assertTrue(is_alive(pid), "an invalid reload stopped the daemon")

        self.write_file("source/a.txt", "a")
        self.wait_for_path("target/a.txt", timeout=3.0)

    def test_sigterm_wins_over_a_following_sighup(self):
        self.make_directories("source", "target")
        self.write_config("source target 30\n")
        self.start()
        pid = self.wait_for_pid()

        os.kill(pid, signal.SIGTERM)
        os.kill(pid, signal.SIGHUP)
        self.wait_until_gone(pid)
        self.assertFalse(os.path.exists(self.pid_file))


class DaemonMoveTest(DaemonTestCase):
    def test_directories_are_merged_and_files_overwritten(self):
        self.make_directories("source/shared", "target/shared")
        self.write_file("source/shared/new.txt", "new")
        self.write_file("target/shared/kept.txt", "kept")
        self.write_file("source/collision.txt", "source")
        self.write_file("target/collision.txt", "target")
        self.write_config("source target 30\n")

        self.start()
        self.wait_for_path("target/shared/new.txt")
        self.assertEqual(self.read_file("target/shared/new.txt"), "new")
        self.assertEqual(self.read_file("target/shared/kept.txt"), "kept")
        self.wait_for(
            lambda: self.read_file("target/collision.txt") == "source",
            "the colliding file to be overwritten",
        )

    def test_move_across_file_systems(self):
        if not os.path.isdir("/dev/shm"):
            self.skipTest("/dev/shm is not available")
        temporary = tempfile.mkdtemp(prefix="lab1-shm-", dir="/dev/shm")
        self.addCleanup(lambda: shutil.rmtree(temporary, ignore_errors=True))
        if os.stat(temporary).st_dev == os.stat(self.work_directory).st_dev:
            self.skipTest("the test directories are on the same file system")

        source = os.path.join(temporary, "source")
        os.makedirs(source)
        with open(os.path.join(source, "file.txt"), "w", encoding="utf-8") as file:
            file.write("across")
        self.make_directories("target")
        self.write_config("%s %s 30\n" % (source, self.path("target")))

        self.start()
        self.wait_for_path("target/file.txt")
        self.assertEqual(self.read_file("target/file.txt"), "across")
        self.assertEqual(os.listdir(source), [])


if __name__ == "__main__":
    unittest.main()