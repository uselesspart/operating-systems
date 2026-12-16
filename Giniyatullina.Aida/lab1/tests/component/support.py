"""Helpers shared by the component tests of the lab1 daemon."""

import os
import shutil
import signal
import subprocess
import tempfile
import time
import unittest

LAB1_ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DAEMON = os.environ.get("LAB1_DAEMON", os.path.join(LAB1_ROOT, "lab1daemon"))

# A stopped process may briefly remain a zombie, so /proc is consulted instead
# of os.kill(pid, 0): a zombie has already released everything the daemon owns.
def process_state(pid):
    try:
        with open("/proc/%d/stat" % pid, encoding="ascii") as status:
            content = status.read()
    except OSError:
        return None
    closing = content.rfind(")")
    if closing == -1 or closing + 2 >= len(content):
        return None
    return content[closing + 2]


def is_alive(pid):
    return process_state(pid) not in (None, "Z")


class DaemonTestCase(unittest.TestCase):
    def setUp(self):
        self.work_directory = tempfile.mkdtemp(prefix="lab1-component-")
        self.pid_file = os.path.join(self.work_directory, "daemon.pid")
        self.extra_processes = []

    def tearDown(self):
        pid = self.read_pid()
        if pid is not None:
            self.terminate_process(pid)
        for process in self.extra_processes:
            if process.poll() is None:
                process.kill()
                process.wait(timeout=5)
        shutil.rmtree(self.work_directory, ignore_errors=True)

    def path(self, *parts):
        return os.path.join(self.work_directory, *parts)

    def make_directories(self, *names):
        for name in names:
            os.makedirs(self.path(name), exist_ok=True)

    def write_config(self, text, name="lab1.conf"):
        config_path = self.path(name)
        with open(config_path, "w", encoding="utf-8") as config:
            config.write(text)
        return config_path

    def write_file(self, relative_path, content):
        absolute_path = self.path(relative_path)
        os.makedirs(os.path.dirname(absolute_path), exist_ok=True)
        with open(absolute_path, "w", encoding="utf-8") as file:
            file.write(content)
        return absolute_path

    def read_file(self, relative_path):
        with open(self.path(relative_path), encoding="utf-8") as file:
            return file.read()

    def read_pid(self):
        try:
            with open(self.pid_file, encoding="ascii") as file:
                content = file.read().strip()
        except OSError:
            return None
        if not content:
            return None
        try:
            return int(content)
        except ValueError:
            return None

    def run_raw(self, *arguments):
        if not os.path.exists(DAEMON):
            self.fail("daemon executable not found: %s (run build.sh first)" % DAEMON)

        environment = os.environ.copy()
        environment["LAB1_PID_FILE"] = self.pid_file
        return subprocess.run(
            [DAEMON, *arguments],
            cwd=self.work_directory,
            env=environment,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            timeout=20,
        )

    def start(self, config_path=None, expect_success=True):
        arguments = () if config_path is None else (config_path,)
        result = self.run_raw(*arguments)
        if expect_success:
            self.assertEqual(
                result.returncode,
                0,
                "daemon failed to start: rc=%d stderr=%s"
                % (result.returncode, result.stderr.strip()),
            )
        return result

    def wait_for(self, predicate, message, timeout=5.0):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if predicate():
                return
            time.sleep(0.05)
        self.fail("timed out after %.1f s waiting for %s" % (timeout, message))

    def wait_for_pid(self, different_from=None, timeout=5.0):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            pid = self.read_pid()
            if pid is not None and pid != different_from and is_alive(pid):
                return pid
            time.sleep(0.05)
        self.fail("daemon did not publish a live pid")

    def wait_until_gone(self, pid, timeout=5.0):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if not is_alive(pid):
                return
            time.sleep(0.05)
        self.fail("process %d is still alive" % pid)

    def wait_for_path(self, relative_path, timeout=5.0):
        self.wait_for(
            lambda: os.path.exists(self.path(relative_path)),
            "path %s" % relative_path,
            timeout,
        )

    def terminate_process(self, pid, timeout=5.0):
        try:
            os.kill(pid, signal.SIGTERM)
        except ProcessLookupError:
            return
        try:
            self.wait_until_gone(pid, timeout)
        except AssertionError:
            try:
                os.kill(pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
            try:
                os.waitpid(pid, 0)
            except ChildProcessError:
                pass

    def stop(self, pid):
        self.terminate_process(pid)
        self.wait_for(
            lambda: not os.path.exists(self.pid_file),
            "the pid file to be removed",
            timeout=5.0,
        )

    def start_sleeper(self):
        process = subprocess.Popen(["sleep", "60"])
        self.extra_processes.append(process)
        return process