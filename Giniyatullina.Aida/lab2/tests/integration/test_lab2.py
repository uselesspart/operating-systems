#!/usr/bin/env python3
"""Integration tests for the lab2 host/client pairs."""

import glob
import os
import re
import select
import shutil
import signal
import stat
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TRANSPORTS = ("pipe", "fifo", "sock")


class Process:
    def __init__(self, command, environment):
        self.command = command
        self.process = subprocess.Popen(
            command,
            cwd=ROOT,
            env=environment,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            bufsize=1,
        )
        self.lines = []

    def read_until(self, needle, timeout):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if any(needle in line for line in self.lines):
                return
            ready, _, _ = select.select([self.process.stdout], [], [], 0.2)
            if ready:
                line = self.process.stdout.readline()
                if line:
                    self.lines.append(line.rstrip())
                    continue
                if self.process.poll() is not None:
                    break
            elif self.process.poll() is not None:
                break
        self.fail("не дождались %r" % needle)

    def read_until_any(self, needles, timeout):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            for needle in needles:
                if any(needle in line for line in self.lines):
                    return needle
            ready, _, _ = select.select([self.process.stdout], [], [], 0.2)
            if ready:
                line = self.process.stdout.readline()
                if line:
                    self.lines.append(line.rstrip())
                    continue
                if self.process.poll() is not None:
                    break
            elif self.process.poll() is not None:
                break
        self.fail("не дождались одного из %r" % (needles,))

    def fail(self, message):
        raise AssertionError(
            "%s\ncommand: %s\noutput:\n%s"
            % (message, " ".join(self.command), "\n".join(self.lines))
        )

    def close(self):
        if self.process.stdout and not self.process.stdout.closed:
            self.process.stdout.close()

    def wait(self, timeout):
        code = self.process.wait(timeout=timeout)
        remaining = self.process.stdout.read()
        if remaining:
            self.lines.extend(remaining.splitlines())
        self.close()
        return code

    def stop(self, sig=signal.SIGTERM, timeout=12.0):
        if self.process.poll() is None:
            self.process.send_signal(sig)
        try:
            return self.process.wait(timeout=timeout)
        except subprocess.TimeoutExpired:
            self.process.kill()
            return self.process.wait(timeout=5.0)
        finally:
            self.close()


class Lab2Test(unittest.TestCase):
    def setUp(self):
        self.processes = []
        self.temporary = tempfile.mkdtemp(prefix="lab2-test-")
        self.environment = os.environ.copy()
        self.environment["QT_QPA_PLATFORM"] = "offscreen"
        self.environment["XDG_RUNTIME_DIR"] = self.temporary
        self.environment.pop("DISPLAY", None)

    def tearDown(self):
        for process in reversed(self.processes):
            if process.process.poll() is None:
                process.stop(signal.SIGKILL, timeout=3.0)
            process.close()
        shutil.rmtree(self.temporary, ignore_errors=True)

    def start_host(self, transport):
        path = ROOT / ("host_%s" % transport)
        self.assertTrue(path.exists(), "нет файла %s" % path)
        process = Process([str(path)], self.environment)
        self.processes.append(process)
        process.read_until("PID", 10.0)
        for line in process.lines:
            match = re.search(r"PID (\d+)", line)
            if match:
                return process, int(match.group(1))
        process.fail("хост не напечатал PID")

    def start_client(self, transport, host_pid):
        path = ROOT / ("client_%s" % transport)
        self.assertTrue(path.exists(), "нет файла %s" % path)
        process = Process([str(path), str(host_pid)], self.environment)
        self.processes.append(process)
        return process

    def session_directory(self, host_pid):
        return Path("/tmp") / ("lab2-%d-%d" % (os.getuid(), host_pid))

    def semaphores(self, host_pid):
        pattern = "/dev/shm/sem.lab2-%d-%d-*" % (os.getuid(), host_pid)
        return glob.glob(pattern)

    def test_all_transport_binaries_exist(self):
        for transport in TRANSPORTS:
            for role in ("host", "client"):
                self.assertTrue((ROOT / ("%s_%s" % (role, transport))).exists())

    def test_full_game_for_each_transport(self):
        for transport in TRANSPORTS:
            with self.subTest(transport=transport):
                self._run_full_game(transport)

    def _run_full_game(self, transport):
        host, host_pid = self.start_host(transport)
        clients = [self.start_client(transport, host_pid) for _ in range(2)]
        for client in clients:
            client.read_until("Подключился как козлёнок", 8.0)

        clients[0].read_until("Ход 1", 10.0)
        clients[0].read_until("Ход 2", 10.0)
        host.read_until("Итог хода 1", 10.0)
        host.read_until("Итог хода 2", 10.0)
        clients[0].read_until_any(["Ход 3", "Хост завершил игру"], 10.0)
        self.assertIn("спрятались", "\n".join(host.lines))

        self.assertEqual(host.stop(signal.SIGTERM), 0)
        for client in clients:
            self.assertEqual(client.wait(8.0), 0)

        self.assertFalse(self.session_directory(host_pid).exists(),
                         "каталог сеанса не удалён")
        self.assertEqual(self.semaphores(host_pid), [], "остались семафоры")

    def test_wrong_transport_is_rejected(self):
        host, host_pid = self.start_host("pipe")
        client = self.start_client("fifo", host_pid)
        client.read_until("Ошибка клиента", 6.0)
        self.assertNotEqual(client.wait(6.0), 0)
        self.assertEqual(host.stop(signal.SIGTERM), 0)
        self.assertFalse(self.session_directory(host_pid).exists())

    def test_handshake_timeout(self):
        fake_host = subprocess.Popen(
            [
                sys.executable,
                "-c",
                "import signal,time; signal.signal(signal.SIGUSR1, signal.SIG_IGN); time.sleep(30)",
            ]
        )
        self.addCleanup(lambda: fake_host.kill())
        directory = self.session_directory(fake_host.pid)
        directory.mkdir(mode=0o700)
        os.chmod(directory, 0o700)
        try:
            client = self.start_client("pipe", fake_host.pid)
            started = time.monotonic()
            self.assertNotEqual(client.wait(9.0), 0)
            elapsed = time.monotonic() - started
            self.assertGreaterEqual(
                elapsed, 4.0,
                "клиент завершился раньше тайм-аута:\n" + "\n".join(client.lines))
        finally:
            shutil.rmtree(directory, ignore_errors=True)

    def test_many_clients_share_one_host(self):
        host, host_pid = self.start_host("sock")
        clients = [self.start_client("sock", host_pid) for _ in range(4)]
        for client in clients:
            client.read_until("Подключился как козлёнок", 8.0)
        clients[0].read_until("Ход 1", 12.0)
        host.read_until("козлят: 4", 12.0)

        self.assertEqual(host.stop(signal.SIGTERM), 0)
        for client in clients:
            self.assertEqual(client.wait(8.0), 0)
        self.assertFalse(self.session_directory(host_pid).exists())
        self.assertEqual(self.semaphores(host_pid), [])

    def test_client_can_reconnect_after_disconnect(self):
        host, host_pid = self.start_host("pipe")
        first = self.start_client("pipe", host_pid)
        first.read_until("Подключился как козлёнок", 8.0)
        first.process.kill()
        first.wait(timeout=5.0)
        first.close()

        second = self.start_client("pipe", host_pid)
        second.read_until("Подключился как козлёнок", 8.0)
        second.read_until("Ход", 10.0)
        self.assertIsNone(host.process.poll(), "хост завершился после отключения клиента")

        self.assertEqual(host.stop(signal.SIGTERM), 0)
        self.assertEqual(second.wait(8.0), 0)
        self.assertFalse(self.session_directory(host_pid).exists())
        self.assertEqual(self.semaphores(host_pid), [])

    def test_client_stops_when_host_is_killed(self):
        host, host_pid = self.start_host("sock")
        client = self.start_client("sock", host_pid)
        client.read_until("Подключился как козлёнок", 8.0)
        host.process.kill()
        host.process.wait(timeout=5.0)
        host.close()
        self.assertNotEqual(client.wait(9.0), 0)
        shutil.rmtree(self.session_directory(host_pid), ignore_errors=True)
        self.assertEqual(self.semaphores(host_pid), [])


if __name__ == "__main__":
    unittest.main(verbosity=2)